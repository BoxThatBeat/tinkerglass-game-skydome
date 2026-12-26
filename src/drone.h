// SPDX-License-Identifier: AGPL-3.0-or-later
/* The aircraft's attitude, from the reader in the goggles' UI (att.h). */
#ifndef SKY_DRONE_H
#define SKY_DRONE_H

#include <signal.h>
#include <stdint.h>

#include "att.h"
#include "dome.h"

typedef struct {
    int lock;
    sky_att_rec *rec;
    char ram[300];
    int have;
    uint64_t base_ms;           /* the OSD's last change, and what it showed and how fast it was turning */
    float base[3], rate[3];     /* yaw, pitch, roll: degrees, degrees a millisecond */
} sky_drone;

/* Creates the record and takes the lock that starts the reader. 0, or -1 with errno. */
int drone_open(sky_drone *d, const volatile sig_atomic_t *stop);
/* 1: *out is the attitude at now_ms; 0: the OSD is not being read (*why, when not NULL: what is missing on it). */
int drone_read(sky_drone *d, uint64_t now_ms, dome_att *out, const char **why);
void drone_close(sky_drone *d);

#endif
