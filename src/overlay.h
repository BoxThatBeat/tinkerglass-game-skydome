// SPDX-License-Identifier: AGPL-3.0-or-later
/* core.display's overlay card, the size of the screen: tg_popup.h frames at $TG_RUN_ROOT/display/overlay, shown
 * while this process holds the overlay's lock. */
#ifndef SKY_OVERLAY_H
#define SKY_OVERLAY_H

#include <signal.h>
#include <stddef.h>
#include <stdint.h>

#include "draw.h"
#include "tg_popup.h"

typedef struct {
    int lock;
    tg_popup_hdr *map;
    size_t len;
    char path[300], ram[300];
} sky_overlay;

/* Waits for the lock while another mod's card holds it, until *stop. 0 shown from the first publish on, -1 with
 * errno (ECANCELED: stopped while waiting). */
int overlay_open(sky_overlay *o, int w, int h, const volatile sig_atomic_t *stop);
/* 1 published, 0 nothing changed. */
int overlay_publish(sky_overlay *o, const uint32_t *canvas, const sky_rect *areas, int n);
void overlay_close(sky_overlay *o);

#endif
