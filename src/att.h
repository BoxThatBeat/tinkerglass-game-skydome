// SPDX-License-Identifier: AGPL-3.0-or-later
/* The aircraft's attitude as its OSD shows it, handed from the reader inside the goggles' UI (preload/) to the
 * game. The game creates the record in RAM and holds the lock while it wants it; the reader works only then. */
#ifndef SKY_ATT_H
#define SKY_ATT_H

#include <stdint.h>

#define SKY_ATT_FILE "skydome.att"      /* in the RAM folder: written 25 times a second */
#define SKY_ATT_LOCK "osd.lock"         /* in the mod's run folder */
#define SKY_ATT_MAGIC 0x54414b53u

enum { SKY_ATT_IDLE, SKY_ATT_SEARCH, SKY_ATT_READ };

typedef struct {
    uint32_t magic;
    uint32_t seq;               /* odd while the reader writes */
    uint32_t state;             /* SKY_ATT_*; SEARCH: an element is not on the OSD (`missing`) */
    int32_t heading;            /* degrees, 0..359, + clockwise */
    int32_t roll10, pitch10;    /* tenths of a degree as Betaflight prints them: roll + right side down, pitch + nose down */
    uint64_t seen_ms;           /* CLOCK_MONOTONIC: when all three were last read */
    uint64_t changed_ms;        /* ... and when one of them last changed */
    char missing[32];
} sky_att_rec;

#endif
