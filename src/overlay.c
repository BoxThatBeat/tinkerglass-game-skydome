// SPDX-License-Identifier: AGPL-3.0-or-later
#include "overlay.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <unistd.h>

#include "tg_contract.h"

#define RAM_NAME "skydome.overlay"

static const char *env_or(const char *name, const char *fallback) {
    const char *v = getenv(name);
    return v && *v ? v : fallback;
}

int overlay_open(sky_overlay *o, int w, int h, const volatile sig_atomic_t *stop) {
    *o = (sky_overlay){ .lock = -1 };
    const char *root = env_or("TG_RUN_ROOT", TG_PATH_RUN);
    char lock[300], link[320];
    snprintf(lock, sizeof lock, "%s/%s", root, TG_FILE_OVERLAY_LOCK);
    snprintf(o->path, sizeof o->path, "%s/%s", root, TG_FILE_OVERLAY);
    /* SKY_RAM_DIR: the host test's; on the goggles the contract's */
    snprintf(o->ram, sizeof o->ram, "%s/%s", env_or("SKY_RAM_DIR", TG_PATH_RAM_TMP), RAM_NAME);
    o->lock = open(lock, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (o->lock < 0) return -1;
    /* core.display's look holds the lock shared for a moment every 20 ms: tried again, as analog's HUD does */
    while (flock(o->lock, LOCK_EX | LOCK_NB) < 0) {
        if (*stop) { overlay_close(o); errno = ECANCELED; return -1; }
        poll(NULL, 0, 100);
    }
    unlink(o->path);                /* a previous writer's, e.g. after a crash */
    unlink(o->ram);
    /* In RAM behind a link, as tg_ui's popup frame: on /data a write can wait for the flash, and 30 frames a second
     * would wear it. Reserved, as a full tmpfs is a SIGBUS at the first write. */
    const size_t len = sizeof(tg_popup_hdr) + (size_t)w * (size_t)h * 4;
    const int fd = open(o->ram, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    if (fd < 0) { overlay_close(o); return -1; }
    const int full = posix_fallocate(fd, 0, (off_t)len);
    tg_popup_hdr *m = full == 0 ? mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
    const int err = full ? full : errno;
    close(fd);
    if (m == MAP_FAILED) { overlay_close(o); errno = err; return -1; }
    *m = (tg_popup_hdr){ .magic = TG_POPUP_MAGIC, .x = 0, .y = 0, .w = w, .h = h };
    o->map = m;
    o->len = len;
    snprintf(link, sizeof link, "%s.new", o->path);
    unlink(link);
    if (symlink(o->ram, link) < 0 || rename(link, o->path) < 0) {
        const int e = errno;
        unlink(link);
        overlay_close(o);
        errno = e;
        return -1;
    }
    return 0;
}

int overlay_publish(sky_overlay *o, const uint32_t *canvas, const sky_rect *areas, int n) {
    tg_popup_rect r[2 * SKY_RECTS];
    if (n > 2 * SKY_RECTS) n = 2 * SKY_RECTS;
    for (int i = 0; i < n; i++) r[i] = (tg_popup_rect){ areas[i].x0, areas[i].y0, areas[i].x1, areas[i].y1 };
    return tg_popup_write_areas(o->map, canvas, o->map->w, 1, r, n);
}

void overlay_close(sky_overlay *o) {
    /* the link first: core.display then finds no card; its mapping of the file outlives the unlink */
    if (o->map) {
        unlink(o->path);
        munmap(o->map, o->len);
        o->map = NULL;
    }
    if (o->ram[0]) unlink(o->ram);
    if (o->lock >= 0) close(o->lock);
    o->lock = -1;
}
