// SPDX-License-Identifier: AGPL-3.0-or-later
/* Host test: the projection's signs, a whole round, and the frames as core.display reads them. With an argument,
 * also writes a few frames there as PPM pictures (over black) to look at. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "att.h"
#include "dome.h"
#include "draw.h"
#include "drone.h"
#include "game.h"
#include "osd.h"
#include "overlay.h"

static int g_fail;
#define CHECK(cond, ...) do { if (!(cond)) { g_fail++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define NEAR(a, b, eps) (fabsf((float)(a) - (float)(b)) <= (eps))

#define W 1920
#define H 1080

static void test_projection(void) {
    const dome_cam cam = dome_camera(W, H, 44.f);
    dome_proj p;
    dome_att level = { 0, 0, 0 };
    dome_project(&cam, &level, (dome_dir){ 0, 0 }, &p);
    CHECK(p.front && NEAR(p.x, W / 2, .01f) && NEAR(p.y, H / 2, .01f) && NEAR(p.off_deg, 0, .05f), "ahead is the centre");
    dome_project(&cam, &level, (dome_dir){ 22, 0 }, &p);
    CHECK(NEAR(p.x, W, 1.f) && NEAR(p.y, H / 2, 1.f), "half the field of view is the right edge: %f", p.x);
    dome_project(&cam, &level, (dome_dir){ 0, 10 }, &p);
    CHECK(p.y < H / 2 && NEAR(p.x, W / 2, .01f), "above the horizon is up the screen");
    /* turning right moves the world left; looking up moves it down */
    dome_project(&cam, &(dome_att){ 10, 0, 0 }, (dome_dir){ 0, 0 }, &p);
    CHECK(p.x < W / 2 && NEAR(p.y, H / 2, .01f), "yaw right: target left");
    dome_project(&cam, &(dome_att){ 0, 10, 0 }, (dome_dir){ 0, 0 }, &p);
    CHECK(p.y > H / 2 && NEAR(p.x, W / 2, .01f), "pitch up: target down");
    /* right side down: what was straight above goes up and to the left */
    dome_project(&cam, &(dome_att){ 0, 0, 30 }, (dome_dir){ 0, 10 }, &p);
    CHECK(p.x < W / 2 && p.y < H / 2, "roll right: above goes up-left (%f,%f)", p.x, p.y);
    /* an attitude that points at the target always has it in the centre, whatever the roll */
    dome_project(&cam, &(dome_att){ -63, 31, 77 }, (dome_dir){ -63, 31 }, &p);
    CHECK(NEAR(p.x, W / 2, .05f) && NEAR(p.y, H / 2, .05f), "pointing at it: centre (%f,%f)", p.x, p.y);
    /* behind: no pixel, but a way to turn */
    dome_project(&cam, &level, (dome_dir){ 150, 0 }, &p);
    CHECK(!p.front && p.ex > .99f, "behind on the right: arrow right");
    dome_project(&cam, &level, (dome_dir){ -150, 0 }, &p);
    CHECK(!p.front && p.ex < -.99f, "behind on the left: arrow left");
    CHECK(NEAR(dome_angle((dome_dir){ 0, 0 }, (dome_dir){ 90, 0 }), 90, .01f), "angle");
    CHECK(NEAR(dome_angle((dome_dir){ 10, 90 }, (dome_dir){ 200, 90 }), 0, .1f), "the zenith is one point");
    CHECK(NEAR(dome_radius_px(&cam, 22.f), W / 2, .5f), "radius");
}

static void test_game(void) {
    game_t g;
    game_init(&g, 7, 5, 4.f, 600);
    uint64_t t = 1000;
    game_start(&g, t, (dome_dir){ 0, 0 });
    CHECK(g.state == GAME_PLAY && dome_angle(g.target, (dome_dir){ 0, 0 }) >= GAME_MIN_APART, "first target away from the view");
    /* looking elsewhere, or only briefly at it, scores nothing */
    for (int i = 0; i < 100; i++) CHECK(game_step(&g, t += 33, (dome_dir){ g.target.az + 10, g.target.el }) == GAME_NONE, "off target");
    for (int i = 0; i < 10; i++) game_step(&g, t += 33, g.target);
    CHECK(g.held_ms > 0 && g.hits == 0, "holding");
    game_step(&g, t += 33, (dome_dir){ g.target.az + 10, g.target.el });
    CHECK(g.held_ms == 0, "looking away starts the hold again");
    /* a stall does not count as a hold */
    game_step(&g, t += 33, g.target);
    CHECK(game_step(&g, t += 5000, g.target) == GAME_NONE && g.hits == 0, "a gap is not a hold");
    int finished = 0, hits = 0;
    for (int i = 0; i < 2000 && !finished; i++) {
        const dome_dir was = g.target;
        const int ev = game_step(&g, t += 33, g.target);
        if (ev == GAME_HIT) {
            hits++;
            CHECK(dome_angle(was, g.target) >= GAME_MIN_APART, "next target apart: %f", dome_angle(was, g.target));
            CHECK(fabsf(g.target.az) <= GAME_AZ_SPAN && g.target.el >= GAME_EL_MIN && g.target.el <= GAME_EL_MAX, "target in the span");
        }
        finished = ev == GAME_FINISHED;
    }
    CHECK(finished && hits == 4 && g.hits == 5 && g.state == GAME_DONE, "five targets end the round (%d)", hits);
    CHECK(g.new_best && g.best_ms == g.time_ms && g.time_ms > 0, "the first round is the best");
    const uint32_t first = g.time_ms;
    game_start(&g, t, (dome_dir){ 0, 0 });
    for (int i = 0; i < 300; i++) game_step(&g, t += 33, (dome_dir){ 170, -80 });      /* dawdle */
    while (g.state == GAME_PLAY) game_step(&g, t += 33, g.target);
    CHECK(!g.new_best && g.best_ms == first && g.time_ms > first, "a slower round keeps the best");
}

static void ppm(const char *dir, const char *name, const uint32_t *px) {
    char path[400];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", W / 2, H / 2);
    for (int y = 0; y < H; y += 2)
        for (int x = 0; x < W; x += 2) {
            const uint32_t p = px[(size_t)y * W + x];
            fputc(p >> 16 & 255, f); fputc(p >> 8 & 255, f); fputc(p & 255, f);
        }
    fclose(f);
}

static size_t lit(const uint32_t *px, sky_rect r) {
    size_t n = 0;
    for (int y = r.y0; y < r.y1; y++)
        for (int x = r.x0; x < r.x1; x++) n += px[(size_t)y * W + x] != 0;
    return n;
}

static void test_frames(const char *tmp, const char *shots) {
    char root[300], dir[320];
    snprintf(root, sizeof root, "%s/run", tmp);
    mkdir(root, 0755);
    snprintf(dir, sizeof dir, "%s/display", root);
    mkdir(dir, 0755);
    setenv("TG_RUN_ROOT", root, 1);
    setenv("SKY_RAM_DIR", tmp, 1);
    sky_canvas c = { .w = W, .h = H, .px = calloc((size_t)W * H, 4) };
    sky_overlay o;
    volatile sig_atomic_t stop = 0;
    CHECK(overlay_open(&o, W, H, &stop) == 0, "overlay_open");
    if (!o.map) return;
    /* the reader's side: what core.display maps through the link */
    char path[340];
    snprintf(path, sizeof path, "%s/overlay", dir);
    struct stat st;
    CHECK(lstat(path, &st) == 0 && S_ISLNK(st.st_mode), "the frame file is behind a link");
    CHECK(stat(path, &st) == 0 && (size_t)st.st_size == sizeof(tg_popup_hdr) + (size_t)W * H * 4, "and has the card's size");
    CHECK(tg_popup_begin(o.map) == 0, "no frame before the first publish");

    const dome_cam cam = dome_camera(W, H, 44.f);
    sky_scene s = { .ring_px = dome_radius_px(&cam, 4.f), .progress = .4f, .hits = 3, .total = 10 };
    sky_rect areas[2 * SKY_RECTS];
    dome_project(&cam, &(dome_att){ 0, 0, 0 }, (dome_dir){ 8, 5 }, &s.target);
    int n = sky_draw(&c, &s, areas);
    CHECK(overlay_publish(&o, c.px, areas, n) == 1, "first frame published");
    const uint32_t seq = tg_popup_begin(o.map);
    CHECK(seq && tg_popup_end(o.map, seq), "a complete frame");
    CHECK(memcmp(tg_popup_pixels(o.map), c.px, (size_t)W * H * 4) == 0, "the file holds the canvas");
    CHECK(lit(c.px, (sky_rect){ 0, 0, W, H }) > 2000, "something is drawn");
    const uint32_t ringpx = c.px[(size_t)(int)s.target.y * W + (int)(s.target.x + s.ring_px)];
    CHECK(ringpx >> 24 == 255 && (ringpx >> 16 & 255) == 255 && (ringpx & 255) == 0, "the ring is opaque amber: %08x", ringpx);
    if (shots) ppm(shots, "1-target", c.px);

    CHECK(overlay_publish(&o, c.px, areas, n) == 0, "the same frame is not published again");

    /* the target moves a little: only its surroundings are dirty, not the screen */
    dome_project(&cam, &(dome_att){ .5f, 0, 0 }, (dome_dir){ 8, 5 }, &s.target);
    n = sky_draw(&c, &s, areas);
    CHECK(overlay_publish(&o, c.px, areas, n) == 1, "moved frame published");
    const tg_popup_rect d = tg_popup_area(o.map, tg_popup_begin(o.map), seq);
    CHECK((d.x1 - d.x0) < 500 && (d.y1 - d.y0) < 500, "dirty box stays small: %dx%d", d.x1 - d.x0, d.y1 - d.y0);
    CHECK(memcmp(tg_popup_pixels(o.map), c.px, (size_t)W * H * 4) == 0, "nothing of the old place is left");

    /* off the screen and behind: an arrow at the edge it lies towards */
    dome_project(&cam, &(dome_att){ 0, 0, 0 }, (dome_dir){ -70, 0 }, &s.target);
    n = sky_draw(&c, &s, areas);
    overlay_publish(&o, c.px, areas, n);
    CHECK(lit(c.px, (sky_rect){ 0, 0, 300, H }) > 500 && lit(c.px, (sky_rect){ W - 300, 0, W, H }) == 0, "arrow on the left");
    if (shots) ppm(shots, "2-arrow", c.px);
    dome_project(&cam, &(dome_att){ 0, 0, 0 }, (dome_dir){ 20, 60 }, &s.target);
    n = sky_draw(&c, &s, areas);
    overlay_publish(&o, c.px, areas, n);
    CHECK(lit(c.px, (sky_rect){ 0, 0, W, 250 }) > 500 && lit(c.px, (sky_rect){ 0, H - 250, W, H }) == 0, "arrow at the top");
    if (shots) ppm(shots, "3-arrow-up", c.px);

    s.done = 1; s.time_ms = 34270; s.best_ms = 31900; s.new_best = 0;
    n = sky_draw(&c, &s, areas);
    overlay_publish(&o, c.px, areas, n);
    CHECK(lit(c.px, (sky_rect){ 0, 0, W, H }) == lit(c.px, (sky_rect){ W / 2 - 400, H / 2 - 100, W / 2 + 400, H / 2 + 100 }), "the result alone, in the middle");
    if (shots) ppm(shots, "4-result", c.px);

    overlay_close(&o);
    CHECK(lstat(path, &st) < 0, "the link goes with the overlay");
    snprintf(path, sizeof path, "%s/skydome.overlay", tmp);
    CHECK(stat(path, &st) < 0, "and the frame file");
    free(c.px);
}

/* The camera of an aircraft: tilted up, wide-angle. */
static void test_camera(void) {
    const dome_cam cam = dome_camera_wide(W, H, 1440, 90.f, 20.f);
    dome_proj p;
    dome_dir v = dome_view(&cam, &(dome_att){ 0, 0, 0 });
    CHECK(NEAR(v.az, 0, .01f) && NEAR(v.el, 20, .01f), "level: the camera looks up by its tilt (%f,%f)", v.az, v.el);
    v = dome_view(&cam, &(dome_att){ 0, 0, 90 });
    CHECK(NEAR(v.az, 20, .01f) && NEAR(v.el, 0, .01f), "right side down: the tilt points right (%f,%f)", v.az, v.el);
    const dome_att a = { 33, -12, 41 };
    dome_project(&cam, &a, dome_view(&cam, &a), &p);
    CHECK(p.front && NEAR(p.x, W / 2, .05f) && NEAR(p.y, H / 2, .05f), "what the camera looks at is the centre (%f,%f)", p.x, p.y);
    dome_project(&cam, &(dome_att){ 0, -20, 0 }, (dome_dir){ 45, 0 }, &p);
    CHECK(NEAR(p.x, W / 2 + 720, 1.f) && NEAR(p.y, H / 2, 1.f), "half the field of view: the picture's edge (%f,%f)", p.x, p.y);
    CHECK(NEAR(dome_radius_px(&cam, 45.f), 720, .5f), "radius");
}

/* The game's side of the aircraft's attitude, with this test as the reader. */
static void test_drone(const char *dir) {
    char run[300];                  /* test_frames set TG_RUN_ROOT to <dir>/run */
    snprintf(run, sizeof run, "%s/run/boxthatbeat_skydome", dir);
    mkdir(run, 0755);
    sky_drone d;
    volatile sig_atomic_t stop = 0;
    CHECK(drone_open(&d, &stop) == 0, "open");
    if (!d.rec) return;
    dome_att a;
    const char *why;
    CHECK(!drone_read(&d, 1000, &a, &why) && !why, "nothing before the reader");
    d.rec->state = SKY_ATT_SEARCH;
    snprintf(d.rec->missing, sizeof d.rec->missing, "roll angle");
    CHECK(!drone_read(&d, 1000, &a, &why) && why && !strcmp(why, "roll angle"), "says what is missing");
    *d.rec = (sky_att_rec){ .magic = SKY_ATT_MAGIC, .state = SKY_ATT_READ, .heading = 350, .roll10 = 1118, .pitch10 = -639,
                            .seen_ms = 1000, .changed_ms = 1000 };
    CHECK(drone_read(&d, 1000, &a, &why) && NEAR(a.yaw, -10, .01f) && NEAR(a.pitch, 63.9f, .01f) && NEAR(a.roll, 111.8f, .01f),
          "Betaflight's signs: nose up is negative there (%f %f %f)", a.yaw, a.pitch, a.roll);
    /* turning right through north at 100 degrees a second: carried on between the OSD's frames, then held */
    d.rec->heading = 0;
    d.rec->seen_ms = d.rec->changed_ms = 1100;
    CHECK(drone_read(&d, 1100, &a, NULL) && NEAR(a.yaw, 0, .01f), "a new number is taken as it is: %f", a.yaw);
    d.rec->seen_ms = 1150;
    CHECK(drone_read(&d, 1150, &a, NULL) && a.yaw > 2.f && a.yaw < 5.f, "carried on: %f", a.yaw);
    d.rec->seen_ms = 1400;
    CHECK(drone_read(&d, 1400, &a, NULL) && NEAR(a.yaw, 0, .01f), "the same number for long: it stopped (%f)", a.yaw);
    CHECK(!drone_read(&d, 2000, &a, NULL), "stale");
    drone_close(&d);
}

/* The OSD's characters, on the panel pictures in this repository (osd_*.png as raw BGRA: run.sh makes them
 * where ImageMagick is). There the OSD lies over the video, which the UI's own picture does not have: a cell
 * over a bright part of it cannot be read, and is not asked for. */
static uint8_t *picture(const char *dir, const char *name) {
    char path[400];
    snprintf(path, sizeof path, "%s/%s.bgra", dir, name);
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    uint8_t *px = malloc((size_t)W * H * 4);
    const size_t got = px ? fread(px, 4, (size_t)W * H, f) : 0;
    fclose(f);
    if (got != (size_t)W * H) { free(px); return NULL; }
    return px;
}

static void grid_of(const uint8_t *px, char *grid) {
    for (int r = 0; r < OSD_ROWS; r++)
        for (int c = 0; c < OSD_COLS; c++)
            grid[r * OSD_COLS + c] = (char)osd_cell(px + ((size_t)r * OSD_CELL_H * W + (size_t)(OSD_X0 + c * OSD_CELL_W)) * 4, W * 4);
}

static int test_osd(const char *dir) {
    /* whole: no cell of the two angles lies over a bright part of the video */
    static const struct { const char *name; int heading; const char *roll, *pitch; int whole; } want[] = {
        { "osd_level", 0, "-00.", " 02.0", 0 },
        { "osd_nose_up", 15, "-00.7", "-63.9", 1 },
        { "osd_roll-right", 27, " 111", " 02.", 0 },
        { "osd_turned", 359, "-00.9", " 03.2", 1 },
    };
    int seen = 0;
    for (size_t i = 0; i < sizeof want / sizeof *want; i++) {
        uint8_t *px = picture(dir, want[i].name);
        if (!px) continue;
        seen++;
        static char grid[OSD_ROWS * OSD_COLS];
        grid_of(px, grid);
        free(px);
        const char *row1 = grid + 1 * OSD_COLS, *row2 = grid + 2 * OSD_COLS, *row3 = grid + 3 * OSD_COLS;
        CHECK(osd_heading(row1 + 2) == want[i].heading, "%s: heading %.3s", want[i].name, row1 + 2);
        CHECK(row2[1] == OSD_ROLL && !strncmp(row2 + 2, want[i].roll, strlen(want[i].roll)), "%s: roll '%.7s'", want[i].name, row2 + 1);
        CHECK(row3[1] == OSD_PITCH && !strncmp(row3 + 2, want[i].pitch, strlen(want[i].pitch)), "%s: pitch '%.7s'", want[i].name, row3 + 1);
        osd_layout l;
        const char *missing = "";
        if (!want[i].whole) continue;
        CHECK(osd_find(grid, &l, &missing) == 0 && l.heading.row == 1 && l.heading.col == 1 && l.roll.row == 2 && l.roll.col == 1 &&
              l.pitch.row == 3 && l.pitch.col == 1, "%s: found where they are (missing: %s)", want[i].name, missing);
        int t = 0;
        CHECK(osd_angle(row3 + 2, &t) == 0 && t == (int)lroundf(strtof(want[i].pitch, NULL) * 10.f), "%s: pitch %d", want[i].name, t);
    }
    int t;
    CHECK(osd_angle(" 111.8", &t) == 0 && t == 1118 && osd_angle("-111.8", &t) == 0 && t == -1118, "three digits");
    CHECK(osd_angle("-00.6 ", &t) == 0 && t == -6 && osd_angle(" 02.0?", &t) == 0 && t == 20, "two digits");
    CHECK(osd_angle("3.74? ", &t) < 0 && osd_angle(" 0.88 ", &t) < 0 && osd_angle(" 12 . ", &t) < 0, "other numbers are no angle");
    CHECK(osd_heading("359") == 359 && osd_heading("360") < 0 && osd_heading("1 5") < 0, "heading");
    return seen;
}

int main(int argc, char **argv) {
    char tmp[] = "/tmp/skydome-test-XXXXXX";
    if (!mkdtemp(tmp)) { perror("mkdtemp"); return 1; }
    test_projection();
    test_game();
    test_frames(tmp, argc > 1 ? argv[1] : NULL);
    test_camera();
    test_drone(tmp);
    const char *pictures = getenv("SKY_OSD_PICTURES");
    const int seen = test_osd(pictures ? pictures : "");
    if (seen < 4) printf("OSD pictures: %d of 4 read (ImageMagick makes them in run.sh)\n", seen);
    char cmd[80];
    snprintf(cmd, sizeof cmd, "rm -rf %s", tmp);
    if (system(cmd)) g_fail++;
    printf(g_fail ? "%d FAILED\n" : "ok\n", g_fail);
    return g_fail != 0;
}
