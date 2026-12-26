// SPDX-License-Identifier: AGPL-3.0-or-later
#include "drone.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "tg_contract.h"

#define MOD_ID "boxthatbeat_skydome"
#define STALE_MS 500            /* no read for this long: the OSD is gone (aircraft off, a menu over it) */
#define AHEAD_MS 100            /* the OSD comes about every 80 ms: carried on at the last rate for this long at most */
#define GAP_MS 400              /* a change after this long says nothing about the rate */

static const char *env_or(const char *name, const char *fallback) {
    const char *v = getenv(name);
    return v && *v ? v : fallback;
}

static float wrap180(float d) {
    while (d > 180.f) d -= 360.f;
    while (d < -180.f) d += 360.f;
    return d;
}

int drone_open(sky_drone *d, const volatile sig_atomic_t *stop) {
    *d = (sky_drone){ .lock = -1 };
    char lock[300];
    snprintf(lock, sizeof lock, "%s/" MOD_ID "/" SKY_ATT_LOCK, env_or("TG_RUN_ROOT", TG_PATH_RUN));
    snprintf(d->ram, sizeof d->ram, "%s/" SKY_ATT_FILE, env_or("SKY_RAM_DIR", TG_PATH_RAM_TMP));
    /* not truncated: a reader of the previous game may still have it mapped for a moment */
    const int fd = open(d->ram, O_RDWR | O_CREAT | O_CLOEXEC, 0666);
    if (fd < 0) return -1;
    fchmod(fd, 0666);               /* the reader writes it from the UI's process */
    if (ftruncate(fd, sizeof *d->rec) < 0) { close(fd); return -1; }
    d->rec = mmap(NULL, sizeof *d->rec, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (d->rec == MAP_FAILED) { d->rec = NULL; return -1; }
    memset(d->rec, 0, sizeof *d->rec);
    d->rec->magic = SKY_ATT_MAGIC;
    d->lock = open(lock, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (d->lock < 0) { drone_close(d); return -1; }
    /* the reader holds it shared for a moment when it looks */
    while (flock(d->lock, LOCK_EX | LOCK_NB) < 0) {
        if (*stop) { drone_close(d); errno = ECANCELED; return -1; }
        poll(NULL, 0, 50);
    }
    return 0;
}

int drone_read(sky_drone *d, uint64_t now_ms, dome_att *out, const char **why) {
    sky_att_rec r;
    int ok = 0;
    for (int i = 0; i < 4 && !ok; i++) {
        const uint32_t s = __atomic_load_n(&d->rec->seq, __ATOMIC_ACQUIRE);
        r = *d->rec;
        ok = !(s & 1u) && s == __atomic_load_n(&d->rec->seq, __ATOMIC_ACQUIRE);
    }
    static char missing[sizeof r.missing];
    if (why) *why = NULL;
    if (ok && r.state == SKY_ATT_SEARCH && why) {
        memcpy(missing, r.missing, sizeof missing);
        missing[sizeof missing - 1] = 0;
        *why = missing;
    }
    if (!ok || r.state != SKY_ATT_READ || now_ms > r.seen_ms + STALE_MS) { d->have = 0; return 0; }
    /* Betaflight: nose down is positive */
    const float v[3] = { (float)r.heading, (float)-r.pitch10 / 10.f, (float)r.roll10 / 10.f };
    if (!d->have) {
        memcpy(d->base, v, sizeof v);
        memset(d->rate, 0, sizeof d->rate);
        d->base_ms = r.changed_ms;
        d->have = 1;
    } else if (r.changed_ms != d->base_ms) {
        const uint64_t gap = r.changed_ms - d->base_ms;
        for (int i = 0; i < 3; i++) {
            const float step = i == 1 ? v[i] - d->base[i] : wrap180(v[i] - d->base[i]);
            d->rate[i] = gap > GAP_MS ? 0.f : .6f * step / (float)(gap < 20 ? 20 : gap) + .4f * d->rate[i];
            d->base[i] = v[i];
        }
        d->base_ms = r.changed_ms;
    }
    const uint64_t age = now_ms > d->base_ms ? now_ms - d->base_ms : 0;
    /* carried on, then back: numbers that stay the same past the next OSD frame mean it stopped turning */
    const float ahead = (float)(age < AHEAD_MS ? age : age < 2 * AHEAD_MS ? 2 * AHEAD_MS - age : 0);
    out->yaw = wrap180(d->base[0] + d->rate[0] * ahead);
    out->pitch = d->base[1] + d->rate[1] * ahead;
    out->roll = wrap180(d->base[2] + d->rate[2] * ahead);
    return 1;
}

void drone_close(sky_drone *d) {
    if (d->lock >= 0) close(d->lock);
    if (d->rec) munmap(d->rec, sizeof *d->rec);
    if (d->ram[0]) unlink(d->ram);
    *d = (sky_drone){ .lock = -1 };
}
