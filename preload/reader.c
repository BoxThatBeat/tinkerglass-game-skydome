// SPDX-License-Identifier: AGPL-3.0-or-later
/*
 * The part inside the goggles' UI: reads the aircraft's heading, roll and pitch off the Betaflight OSD that the
 * UI draws, for the game (src/att.h). The UI's picture is the only place the OSD's characters can be had; this
 * reads the few cells of the three numbers from it, on a thread of its own, and only while the game holds its
 * lock. It hooks nothing and draws nothing.
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include "att.h"
#include "osd.h"
#include "tg.h"

TG_MOD("boxthatbeat_skydome");

#define FRAME_SIZE ((long)TG_SCREEN_W * TG_SCREEN_H * 4)
#define MAX_FB 4
#define IDLE_MS 500             /* between looks at the game's lock */
#define READ_MS 40              /* Betaflight sends its OSD about 12 times a second */
#define SEARCH_MS 2000          /* a search reads whole pictures */
#define LOST_READS 25           /* this many reads without the numbers: search again */
#define LINE_BYTES (OSD_VALUE_CELLS * OSD_CELL_W * 4)

static const tg_host *H;
static char g_lock[300];

static uint64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}
static void nap(int ms) {
    struct timespec ts = { ms / 1000, (ms % 1000) * 1000000L };
    nanosleep(&ts, NULL);
}

/* 1 while the game holds its lock. */
static int wanted(void) {
    const int fd = open(g_lock, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    const int held = flock(fd, LOCK_SH | LOCK_NB) < 0 && errno == EWOULDBLOCK;
    close(fd);
    return held;
}

/* The UI's pictures: its mappings of exactly one screen of BGRA, as core.display finds them for a screenshot.
 * Looked up before every read: a mapping that went away must not be read. */
static int framebuffers(const uint8_t *fbs[MAX_FB]) {
    FILE *f = fopen("/proc/self/maps", "re");
    if (!f) return 0;
    char line[512];
    int n = 0;
    while (n < MAX_FB && fgets(line, sizeof line, f)) {
        unsigned long start, end;
        char perms[8];
        if (sscanf(line, "%lx-%lx %7s", &start, &end, perms) == 3 && perms[0] == 'r' && (long)(end - start) == FRAME_SIZE)
            fbs[n++] = (const uint8_t *)start;
    }
    fclose(f);
    return n;
}

static void copy_cells(const uint8_t *fb, int row, int col, int cells, uint8_t *dst) {
    const size_t bytes = (size_t)cells * OSD_CELL_W * 4;
    const uint8_t *src = fb + ((size_t)row * OSD_CELL_H * TG_SCREEN_W + (size_t)(OSD_X0 + col * OSD_CELL_W)) * 4;
    for (int y = 0; y < OSD_CELL_H; y++) memcpy(dst + (size_t)y * bytes, src + (size_t)y * TG_SCREEN_W * 4, bytes);
}

/* The characters of `cells` cells right of a symbol. Copied twice: the UI may be drawing this picture, and a
 * number half old and half new reads as a wrong one. -1: it kept changing. */
static int cells_read(const uint8_t *fb, osd_pos at, int cells, char *out) {
    static uint8_t a[LINE_BYTES * OSD_CELL_H], b[LINE_BYTES * OSD_CELL_H];
    const size_t stride = (size_t)cells * OSD_CELL_W * 4, bytes = stride * OSD_CELL_H;
    copy_cells(fb, at.row, at.col + 1, cells, a);
    copy_cells(fb, at.row, at.col + 1, cells, b);
    if (memcmp(a, b, bytes)) {
        copy_cells(fb, at.row, at.col + 1, cells, a);
        if (memcmp(a, b, bytes)) return -1;
    }
    for (int i = 0; i < cells; i++) out[i] = (char)osd_cell(a + (size_t)i * OSD_CELL_W * 4, (int)stride);
    return 0;
}

/* v: heading, roll, pitch. */
static int values_read(const uint8_t *fb, const osd_layout *l, int v[3]) {
    char c[OSD_VALUE_CELLS];
    if (cells_read(fb, l->heading, 3, c) < 0 || (v[0] = osd_heading(c)) < 0) return -1;
    if (cells_read(fb, l->roll, OSD_VALUE_CELLS, c) < 0 || osd_angle(c, &v[1]) < 0) return -1;
    if (cells_read(fb, l->pitch, OSD_VALUE_CELLS, c) < 0 || osd_angle(c, &v[2]) < 0) return -1;
    return 0;
}

static int search(const uint8_t *fb, osd_layout *l, const char **missing) {
    static uint8_t line[OSD_COLS * OSD_CELL_W * 4 * OSD_CELL_H];
    static char grid[OSD_ROWS * OSD_COLS];
    for (int r = 0; r < OSD_ROWS; r++) {
        copy_cells(fb, r, 0, OSD_COLS, line);
        for (int c = 0; c < OSD_COLS; c++)
            grid[r * OSD_COLS + c] = (char)osd_cell(line + (size_t)c * OSD_CELL_W * 4, OSD_COLS * OSD_CELL_W * 4);
    }
    return osd_find(grid, l, missing);
}

static void publish(sky_att_rec *rec, int state, const int v[3], uint64_t seen, uint64_t changed, const char *missing) {
    __atomic_add_fetch(&rec->seq, 1, __ATOMIC_ACQ_REL);
    rec->state = (uint32_t)state;
    if (v) { rec->heading = v[0]; rec->roll10 = v[1]; rec->pitch10 = v[2]; rec->seen_ms = seen; rec->changed_ms = changed; }
    snprintf(rec->missing, sizeof rec->missing, "%s", missing ? missing : "");
    __atomic_add_fetch(&rec->seq, 1, __ATOMIC_ACQ_REL);
}

/* One game: until its lock is free again. */
static void serve(sky_att_rec *rec) {
    osd_layout layout;
    int found = 0, lost = 0, have_cur = 0, cur[3] = { 0 }, last[MAX_FB][3], have[MAX_FB] = { 0 };
    const uint8_t *fbs[MAX_FB], *was[MAX_FB] = { 0 };
    const char *told = NULL;
    uint64_t search_at = 0, check_at = 0, changed = 0;
    for (;;) {
        const uint64_t now = now_ms();
        if (now >= check_at) {
            if (!wanted()) break;
            check_at = now + IDLE_MS;
        }
        const int n = framebuffers(fbs);
        if (!found) {
            if (now < search_at) { nap(READ_MS); continue; }
            search_at = now + SEARCH_MS;
            const char *missing = n ? "the OSD" : "the UI's picture";
            for (int i = 0; i < n && !found; i++) found = search(fbs[i], &layout, &missing) == 0;
            if (found) {
                TG_LOG(H, TG_INFO, "OSD found: heading at %d,%d roll at %d,%d pitch at %d,%d", layout.heading.row, layout.heading.col,
                       layout.roll.row, layout.roll.col, layout.pitch.row, layout.pitch.col);
                told = NULL;
                lost = 0;
                memset(have, 0, sizeof have);
            } else {
                if (missing != told) TG_LOG(H, TG_WARN, "no aircraft attitude: %s is not on the OSD", missing);
                told = missing;
                publish(rec, SKY_ATT_SEARCH, NULL, 0, 0, missing);
            }
            continue;
        }
        int any = 0;
        for (int i = 0; i < n; i++) {
            int v[3];
            if (fbs[i] != was[i]) have[i] = 0;
            was[i] = fbs[i];
            if (values_read(fbs[i], &layout, v) < 0) { have[i] = 0; continue; }
            any = 1;
            /* the UI draws into its pictures in turn: the one whose numbers just changed is the newer */
            const int fresh = !have[i] || memcmp(v, last[i], sizeof v);
            memcpy(last[i], v, sizeof v);
            have[i] = 1;
            if ((!have_cur || fresh) && (!have_cur || memcmp(v, cur, sizeof v))) {
                memcpy(cur, v, sizeof v);
                have_cur = 1;
                changed = now;
            }
        }
        if (any) {
            lost = 0;
            publish(rec, SKY_ATT_READ, cur, now, changed, NULL);
        } else if (++lost >= LOST_READS) {
            TG_LOG(H, TG_INFO, "OSD lost: searching again");
            found = have_cur = 0;
            search_at = 0;
        }
        nap(READ_MS);
    }
    publish(rec, SKY_ATT_IDLE, NULL, 0, 0, NULL);
}

static void *reader(void *arg) {
    (void)arg;
    for (;;) {
        nap(IDLE_MS);
        if (!wanted()) continue;
        const int fd = open(TG_PATH_RAM_TMP "/" SKY_ATT_FILE, O_RDWR | O_CLOEXEC);
        if (fd < 0) continue;
        sky_att_rec *rec = mmap(NULL, sizeof *rec, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        close(fd);
        if (rec == MAP_FAILED) continue;
        if (rec->magic == SKY_ATT_MAGIC) serve(rec);
        munmap(rec, sizeof *rec);
    }
    return NULL;
}

__attribute__((visibility("default"))) int tg_mod_init(const tg_host *h) {
    H = h;
    char run[256];
    if (h->path(TG_PATH_KIND_RUN, NULL, run, sizeof run) < 0) return -1;
    snprintf(g_lock, sizeof g_lock, "%s/%s", run, SKY_ATT_LOCK);
    pthread_t th;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    const int rc = pthread_create(&th, &a, reader, NULL);
    pthread_attr_destroy(&a);
    if (rc) { TG_LOG(h, TG_ERROR, "no reader thread: %s", strerror(rc)); return -1; }
    return 0;
}
