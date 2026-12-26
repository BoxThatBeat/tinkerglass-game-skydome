// SPDX-License-Identifier: AGPL-3.0-or-later
#include "draw.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define AMBER 0xffb000u
#define GREEN 0x40e070u
#define WHITE 0xffffffu
#define EDGE 80                 /* the arrow stays this far inside the screen: clear of the lens' edge blur */

/* 5x7, the HD44780's digits: all the text this needs */
static const char GLYPHS[] = "0123456789/.:";
static const uint8_t FONT[][7] = {
    { 0x0e, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0e }, { 0x04, 0x0c, 0x04, 0x04, 0x04, 0x04, 0x0e },
    { 0x0e, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1f }, { 0x1f, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0e },
    { 0x02, 0x06, 0x0a, 0x12, 0x1f, 0x02, 0x02 }, { 0x1f, 0x10, 0x1e, 0x01, 0x01, 0x11, 0x0e },
    { 0x06, 0x08, 0x10, 0x1e, 0x11, 0x11, 0x0e }, { 0x1f, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 },
    { 0x0e, 0x11, 0x11, 0x0e, 0x11, 0x11, 0x0e }, { 0x0e, 0x11, 0x11, 0x0f, 0x01, 0x02, 0x0c },
    { 0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10 }, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0c, 0x0c },
    { 0x00, 0x0c, 0x0c, 0x00, 0x0c, 0x0c, 0x00 },
};

static float clamp01(float v) { return v < 0.f ? 0.f : v > 1.f ? 1.f : v; }

/* the more opaque of what is there and this: the shapes of one frame do not blend with each other */
static void put(sky_canvas *c, int x, int y, uint32_t rgb, float cov) {
    const uint32_t a = (uint32_t)(clamp01(cov) * 255.f + .5f);
    uint32_t *p = &c->px[(size_t)y * (size_t)c->w + (size_t)x];
    if (a <= *p >> 24) return;
    *p = a << 24 | (((rgb >> 16) & 255) * a / 255) << 16 | (((rgb >> 8) & 255) * a / 255) << 8 | (rgb & 255) * a / 255;
}

static sky_rect clip(const sky_canvas *c, float x0, float y0, float x1, float y1) {
    sky_rect r = { (int)floorf(x0), (int)floorf(y0), (int)ceilf(x1) + 1, (int)ceilf(y1) + 1 };
    if (r.x0 < 0) r.x0 = 0;
    if (r.y0 < 0) r.y0 = 0;
    if (r.x1 > c->w) r.x1 = c->w;
    if (r.y1 > c->h) r.y1 = c->h;
    if (r.x1 < r.x0) r.x1 = r.x0;
    if (r.y1 < r.y0) r.y1 = r.y0;
    return r;
}

static void join(sky_rect *into, sky_rect r) {
    if (r.x1 <= r.x0 || r.y1 <= r.y0) return;
    if (into->x1 <= into->x0 || into->y1 <= into->y0) { *into = r; return; }
    if (r.x0 < into->x0) into->x0 = r.x0;
    if (r.y0 < into->y0) into->y0 = r.y0;
    if (r.x1 > into->x1) into->x1 = r.x1;
    if (r.y1 > into->y1) into->y1 = r.y1;
}

/* A ring of radius r and width t; `part` < 1 keeps that share of it, clockwise from the top. */
static sky_rect ring(sky_canvas *c, float cx, float cy, float r, float t, float part, uint32_t rgb) {
    const float o = r + t / 2.f + 1.f;
    const sky_rect b = clip(c, cx - o, cy - o, cx + o, cy + o);
    for (int y = b.y0; y < b.y1; y++)
        for (int x = b.x0; x < b.x1; x++) {
            const float dx = (float)x - cx, dy = (float)y - cy;
            const float cov = .5f + t / 2.f - fabsf(sqrtf(dx * dx + dy * dy) - r);
            if (cov <= 0.f) continue;
            if (part < 1.f) {
                float ang = atan2f(dx, -dy) / 6.2831853f;
                if (ang < 0.f) ang += 1.f;
                if (ang > part) continue;
            }
            put(c, x, y, rgb, cov);
        }
    return b;
}

/* A triangle with its tip at (tx, ty), pointing along (ex, ey). */
static sky_rect arrow(sky_canvas *c, float tx, float ty, float ex, float ey, float len, float half, uint32_t rgb) {
    const float bx = tx - ex * len, by = ty - ey * len;
    const float ax = bx - ey * half, ay = by + ex * half, cx2 = bx + ey * half, cy2 = by - ex * half;
    float x0 = tx, x1 = tx, y0 = ty, y1 = ty;
    const float xs[] = { ax, cx2 }, ys[] = { ay, cy2 };
    for (int i = 0; i < 2; i++) {
        if (xs[i] < x0) x0 = xs[i];
        if (xs[i] > x1) x1 = xs[i];
        if (ys[i] < y0) y0 = ys[i];
        if (ys[i] > y1) y1 = ys[i];
    }
    const sky_rect b = clip(c, x0, y0, x1, y1);
    for (int y = b.y0; y < b.y1; y++)
        for (int x = b.x0; x < b.x1; x++) {
            const float px = (float)x, py = (float)y;
            const float e1 = (ax - tx) * (py - ty) - (ay - ty) * (px - tx);
            const float e2 = (cx2 - ax) * (py - ay) - (cy2 - ay) * (px - ax);
            const float e3 = (tx - cx2) * (py - cy2) - (ty - cy2) * (px - cx2);
            if ((e1 >= 0 && e2 >= 0 && e3 >= 0) || (e1 <= 0 && e2 <= 0 && e3 <= 0)) put(c, x, y, rgb, 1.f);
        }
    return b;
}

/* Centred on cx, its top at y. */
static sky_rect text(sky_canvas *c, float cx, float y, int scale, const char *s, uint32_t rgb) {
    const int n = (int)strlen(s), wide = (n * 6 - 1) * scale;
    const int left = (int)cx - wide / 2, top = (int)y;
    for (int i = 0; i < n; i++) {
        const char *g = strchr(GLYPHS, s[i]);
        if (!g || !s[i]) continue;                      /* a space, or what the font lacks */
        const uint8_t *rows = FONT[g - GLYPHS];
        for (int row = 0; row < 7; row++)
            for (int col = 0; col < 5; col++) {
                if (!(rows[row] >> (4 - col) & 1)) continue;
                const int gx = left + (i * 6 + col) * scale, gy = top + row * scale;
                for (int yy = gy; yy < gy + scale; yy++)
                    for (int xx = gx; xx < gx + scale; xx++)
                        if (xx >= 0 && yy >= 0 && xx < c->w && yy < c->h) put(c, xx, yy, rgb, 1.f);
            }
    }
    return clip(c, (float)left, (float)top, (float)(left + wide), (float)(top + 7 * scale));
}

static void tenths(char *out, size_t n, uint32_t ms) { snprintf(out, n, "%u.%u", ms / 1000, ms % 1000 / 100); }

int sky_draw(sky_canvas *c, const sky_scene *s, sky_rect *areas) {
    int n = 0;
    for (int i = 0; i < c->nwas; i++) {
        const sky_rect r = c->was[i];
        for (int y = r.y0; y < r.y1; y++)
            memset(&c->px[(size_t)y * (size_t)c->w + (size_t)r.x0], 0, (size_t)(r.x1 - r.x0) * 4);
        areas[n++] = r;
    }
    sky_rect now[SKY_RECTS] = { { 0 } };
    const float mx = (float)c->w / 2.f, my = (float)c->h / 2.f;
    char buf[24];
    if (s->hidden) {
        /* only the previous frame's clearing */
    } else if (s->done) {
        tenths(buf, sizeof buf, s->time_ms);
        join(&now[0], text(c, mx, my - 80.f, 12, buf, s->new_best ? GREEN : WHITE));
        if (!s->new_best && s->best_ms) {
            tenths(buf, sizeof buf, s->best_ms);
            join(&now[0], text(c, mx, my + 40.f, 6, buf, GREEN));
        }
    } else {
        /* the centre mark: where the view points */
        join(&now[0], ring(c, mx, my, 14.f, 2.f, 1.f, WHITE));
        join(&now[0], ring(c, mx, my, 1.5f, 3.f, 1.f, WHITE));
        const dome_proj *t = &s->target;
        snprintf(buf, sizeof buf, "%d/%d", s->hits, s->total);
        if (t->front && t->x >= 0.f && t->y >= 0.f && t->x < (float)c->w && t->y < (float)c->h) {
            const float r = s->ring_px < 24.f ? 24.f : s->ring_px;
            join(&now[1], ring(c, t->x, t->y, r, 6.f, 1.f, AMBER));
            if (s->progress > 0.f) join(&now[1], ring(c, t->x, t->y, r - 14.f, 8.f, s->progress, GREEN));
            join(&now[1], ring(c, t->x, t->y, 2.f, 5.f, 1.f, AMBER));
            join(&now[1], text(c, t->x, t->y + r + 14.f, 4, buf, AMBER));
        } else {
            const float ax = fabsf(t->ex), ay = fabsf(t->ey);
            const float kx = ax > 1e-4f ? (mx - EDGE) / ax : 1e9f, ky = ay > 1e-4f ? (my - EDGE) / ay : 1e9f;
            const float k = kx < ky ? kx : ky;
            const float px = mx + t->ex * k, py = my + t->ey * k;
            join(&now[1], arrow(c, px + t->ex * 36.f, py + t->ey * 36.f, t->ex, t->ey, 56.f, 28.f, AMBER));
            join(&now[1], text(c, px - t->ex * 90.f, py - t->ey * 90.f - 14.f, 4, buf, AMBER));
        }
    }
    c->nwas = 0;
    for (int i = 0; i < SKY_RECTS; i++)
        if (now[i].x1 > now[i].x0 && now[i].y1 > now[i].y0) {
            c->was[c->nwas++] = now[i];
            areas[n++] = now[i];
        }
    return n;
}
