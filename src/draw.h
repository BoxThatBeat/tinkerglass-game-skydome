// SPDX-License-Identifier: AGPL-3.0-or-later
/* The picture: a target ring or an arrow to it, the count beside it, the result of a round. Drawn into a canvas of
 * the screen in the overlay card's pixels (premultiplied BGRA words, tg_popup.h). */
#ifndef SKY_DRAW_H
#define SKY_DRAW_H

#include <stdint.h>

#include "dome.h"

typedef struct { int x0, y0, x1, y1; } sky_rect;        /* x1, y1 exclusive */

#define SKY_RECTS 4
typedef struct {
    uint32_t *px;
    int w, h;
    sky_rect was[SKY_RECTS];        /* what the previous frame drew: cleared before the next */
    int nwas;
} sky_canvas;

typedef struct {
    int hidden;                     /* nothing: there is no attitude to place anything by */
    int done;                       /* the result of a round instead of a target */
    dome_proj target;
    float ring_px;                  /* the ring is as wide as the aim allows: the centre inside it is a hold */
    float progress;                 /* 0..1 of the hold */
    int hits, total;
    uint32_t time_ms, best_ms;
    int new_best;
} sky_scene;

/* Draws the scene and names every place that can differ from the previous frame (at most 2 * SKY_RECTS):
 * core.display copies one box around all changed pixels, so everything drawn stays near the target. */
int sky_draw(sky_canvas *c, const sky_scene *s, sky_rect *areas);

#endif
