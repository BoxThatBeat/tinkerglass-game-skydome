// SPDX-License-Identifier: AGPL-3.0-or-later
/*
 * skydome: targets on a sphere at infinity, drawn on core.display's overlay card.
 *
 *   skydome toggle   the menu's switch: stops the running one, else starts one in the background
 *   skydome run      in the foreground, until SIGTERM or SIGINT
 *
 * The attitude comes from the goggles' head tracker (core.hub), or from the aircraft: its Betaflight OSD, read
 * by this mod's part in the goggles' UI (preload/, drone.h). Everything after that only sees a dome_att.
 */
#include <errno.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "dome.h"
#include "draw.h"
#include "drone.h"
#include "game.h"
#include "overlay.h"
#include "tg_contract.h"
#include "tg_hub.h"
#include "tg_status.h"

#define MOD_ID "boxthatbeat_skydome"
#define STATE_FILE "skydome.pid"        /* mod.json's menu[0].state names the same file */
#define FRAME_MS 33                     /* the head tracker gives 100 samples a second; the UI copies each frame */
#define AIRCRAFT_EL 15.f                 /* targets this far above and below where a hovering aircraft's camera looks */
#define STOP_WAIT_MS 2000

static volatile sig_atomic_t g_stop;
static void on_stop(int sig) { (void)sig; g_stop = 1; }

static uint64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

/* ---- settings: $TG_CONFIG_FILE holds only what someone set; the defaults are mod.json's ---- */

typedef struct { int fov, targets; float aim_deg; int hold_ms, aircraft, cam_angle, cam_fov, wide; } settings_t;

static void settings_read(settings_t *s) {
    *s = (settings_t){ .fov = 44, .targets = 10, .aim_deg = 4.f, .hold_ms = 600, .cam_angle = 20, .cam_fov = 94 };
    const char *path = getenv("TG_CONFIG_FILE");
    FILE *f = path && *path ? fopen(path, "re") : NULL;
    if (!f) return;
    char line[160];
    while (fgets(line, sizeof line, f)) {
        char *v = strchr(line, '=');
        if (!v) continue;
        *v++ = 0;
        v[strcspn(v, "\r\n")] = 0;
        if (!strcmp(line, "fov")) s->fov = atoi(v);
        else if (!strcmp(line, "targets")) s->targets = atoi(v);
        else if (!strcmp(line, "aim")) s->aim_deg = !strcmp(v, "Large") ? 6.f : !strcmp(v, "Small") ? 2.5f : 4.f;
        else if (!strcmp(line, "hold")) s->hold_ms = !strcmp(v, "Short") ? 300 : !strcmp(v, "Long") ? 1000 : 600;
        else if (!strcmp(line, "source")) s->aircraft = !strcmp(v, "Aircraft");
        else if (!strcmp(line, "cam_angle")) s->cam_angle = atoi(v);
        else if (!strcmp(line, "cam_fov")) s->cam_fov = atoi(v);
        else if (!strcmp(line, "picture")) s->wide = !strcmp(v, "16:9");
    }
    fclose(f);
    if (s->fov < 30 || s->fov > 120) s->fov = 44;
    if (s->targets < 5 || s->targets > 30) s->targets = 10;
    if (s->cam_angle < 0 || s->cam_angle > 60) s->cam_angle = 20;
    if (s->cam_fov < 60 || s->cam_fov > 170) s->cam_fov = 94;
}

/* ---- the game on the overlay ---- */

static float wrap180(float d) {
    while (d > 180.f) d -= 360.f;
    while (d < -180.f) d += 360.f;
    return d;
}

/* The head tracker: waits up to a frame for a sample. 1: *att is new. */
typedef struct { int fd; uint64_t retry_at; } head_t;

static int head_next(head_t *h, dome_att *att) {
    if (h->fd < 0) {
        if (now_ms() < h->retry_at) { poll(NULL, 0, FRAME_MS); return 0; }
        int st = 0;
        tg_hub_welcome w;
        h->fd = tg_hub_open("skydome", &w, &st);
        if (h->fd >= 0 && tg_hub_subscribe(h->fd, TG_HUB_TOPIC_IMU) != TG_HUB_OK) { tg_hub_close(h->fd); h->fd = -1; }
        if (h->fd < 0) {
            if (!h->retry_at) fprintf(stderr, "skydome: no head tracker yet: %s\n", tg_hub_strerror(st));
            h->retry_at = now_ms() + 1000;
            return 0;
        }
    }
    tg_hub_msg m;
    const int got = tg_hub_recv(h->fd, &m, FRAME_MS);
    if (got < 0) {                      /* the hub went away; tgd starts it again */
        tg_hub_close(h->fd);
        h->fd = -1;
        h->retry_at = now_ms() + 1000;
        return 0;
    }
    if (got == 0 || m.hdr.type != TG_HUB_SAMPLE || m.hdr.topic != TG_HUB_TOPIC_IMU) return 0;
    tg_hub_imu_ypr(&m.u.imu, &att->yaw, &att->pitch, &att->roll);
    return 1;
}

static int play(void) {
    settings_t set;
    settings_read(&set);
    sky_canvas canvas = { .w = TG_SCREEN_W, .h = TG_SCREEN_H };
    canvas.px = calloc((size_t)canvas.w * (size_t)canvas.h, 4);
    if (!canvas.px) { fprintf(stderr, "skydome: no memory for the canvas\n"); return 1; }
    sky_overlay ovl;
    if (overlay_open(&ovl, canvas.w, canvas.h, &g_stop) < 0) {
        if (errno != ECANCELED) fprintf(stderr, "skydome: no overlay: %s\n", strerror(errno));
        free(canvas.px);
        return errno == ECANCELED ? 0 : 1;
    }
    sky_drone drone = { .lock = -1 };
    if (set.aircraft && drone_open(&drone, &g_stop) < 0) {
        if (errno != ECANCELED) fprintf(stderr, "skydome: no aircraft attitude: %s\n", strerror(errno));
        overlay_close(&ovl);
        free(canvas.px);
        return errno == ECANCELED ? 0 : 1;
    }
    /* the aircraft's picture is 4:3 in the middle of the screen unless it sends 16:9 */
    const dome_cam cam = set.aircraft
        ? dome_camera_wide(canvas.w, canvas.h, set.wide ? canvas.w : canvas.h * 4 / 3, (float)set.cam_fov, (float)set.cam_angle)
        : dome_camera(canvas.w, canvas.h, (float)set.fov);
    game_t game;
    game_init(&game, (uint32_t)now_ms() | 1u, set.targets, set.aim_deg, set.hold_ms);
    if (set.aircraft) {
        game.el_min = (float)set.cam_angle - AIRCRAFT_EL;
        game.el_max = (float)set.cam_angle + AIRCRAFT_EL;
    }

    head_t head = { .fd = -1 };
    int have = 0, started = 0, shown = 0;
    float yaw0 = 0.f;                   /* neither yaw has a fixed zero: each round takes its own */
    dome_att att = { 0 };
    uint64_t frame_at = 0;
    const char *told = NULL;
    while (!g_stop) {
        if (set.aircraft) {
            const char *why;
            poll(NULL, 0, FRAME_MS);
            have = drone_read(&drone, now_ms(), &att, &why);
            if (why && (!told || strcmp(why, told))) fprintf(stderr, "skydome: waiting for the OSD: no %s on it\n", why);
            told = why;
        } else if (head_next(&head, &att)) {
            have = 1;
        }
        const uint64_t now = now_ms();
        sky_rect areas[2 * SKY_RECTS];
        if (!have) {                    /* no OSD (the aircraft is off, a menu covers it): nothing stays on the picture */
            if (shown) overlay_publish(&ovl, canvas.px, areas, sky_draw(&canvas, &(sky_scene){ .hidden = 1 }, areas));
            shown = 0;
            continue;
        }
        if (!set.aircraft && now - frame_at < FRAME_MS) continue;
        frame_at = now;

        const int begin = game.state == GAME_DONE && (!started || now - game.done_ms >= GAME_RESULT_MS);
        if (begin) yaw0 = att.yaw;
        const dome_att rel = { wrap180(att.yaw - yaw0), att.pitch, att.roll };
        const dome_dir view = dome_view(&cam, &rel);
        if (begin) {
            game_start(&game, now, view);
            started = 1;
        }
        /* an aircraft's round is timed from its first target: the pilot takes off and gets there first */
        if (game_step(&game, now, view) == GAME_HIT && set.aircraft && game.hits == 1) game.start_ms = now;

        sky_scene sc = { .done = game.state == GAME_DONE, .ring_px = dome_radius_px(&cam, set.aim_deg),
                         .progress = (float)game.held_ms / (float)game.hold_ms, .hits = game.hits, .total = game.total,
                         .time_ms = game.time_ms, .best_ms = game.best_ms, .new_best = game.new_best };
        dome_project(&cam, &rel, game.target, &sc.target);
        overlay_publish(&ovl, canvas.px, areas, sky_draw(&canvas, &sc, areas));
        shown = 1;
    }
    if (head.fd >= 0) tg_hub_close(head.fd);
    if (set.aircraft) drone_close(&drone);
    overlay_close(&ovl);
    free(canvas.px);
    return 0;
}

/* ---- the switch ---- */

static void state_path(char *out, size_t n) {
    const char *root = getenv("TG_RUN_ROOT");
    snprintf(out, n, "%s/" MOD_ID "/" STATE_FILE, root && *root ? root : TG_PATH_RUN);
}

static long running(const char *path) {
    char buf[256];
    tg_status s;
    if (tg_status_read(path, buf, sizeof buf) < 0) return 0;
    tg_status_parse(buf, &s);
    return s.pid > 1 && tg_status_writer_alive(&s) ? s.pid : 0;
}

static int toggle(void) {
    char path[300];
    state_path(path, sizeof path);
    const long pid = running(path);
    if (pid) {
        kill((pid_t)pid, SIGTERM);
        for (int waited = 0; waited < STOP_WAIT_MS && running(path); waited += 50) poll(NULL, 0, 50);
        if (running(path)) { fprintf(stderr, "skydome: %ld did not stop\n", pid); return 1; }
        unlink(path);
        return 0;
    }
    /* the switch reads the state file after this process ends: the child has written it by then */
    int ready[2];
    if (pipe(ready) < 0) return 1;
    const pid_t child = fork();
    if (child < 0) return 1;
    if (child > 0) {
        char ok = 0;
        close(ready[1]);
        return read(ready[0], &ok, 1) == 1 && ok == 1 ? 0 : 1;
    }
    close(ready[0]);
    char self[96];
    tg_status_self(self, sizeof self);
    const char ok = tg_status_store(path, self) == 0;
    if (!ok) fprintf(stderr, "skydome: cannot write %s: %s\n", path, strerror(errno));
    if (write(ready[1], &ok, 1) != 1 || !ok) _exit(1);
    close(ready[1]);
    const int rc = play();
    unlink(path);
    _exit(rc);
}

int main(int argc, char **argv) {
    struct sigaction sa = { .sa_handler = on_stop };
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    const char *cmd = argc > 1 ? argv[1] : "toggle";
    if (!strcmp(cmd, "toggle")) return toggle();
    if (!strcmp(cmd, "run")) return play();
    fprintf(stderr, "usage: skydome toggle | run\n");
    return 2;
}
