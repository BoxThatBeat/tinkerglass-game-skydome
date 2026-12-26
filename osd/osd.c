// SPDX-License-Identifier: AGPL-3.0-or-later
#include "osd.h"

#include <stddef.h>
#include <stdlib.h>

#include "glyphs.h"

#define LIT 128             /* a white, opaque pixel: the characters' fill, not their dark outline */
#define MATCH_MAX 6         /* blocks that may differ from a character's picture */
#define MATCH_LEAD 3        /* ... and by how many the next best must be worse */

int osd_cell(const uint8_t *bgra, int stride) {
    uint16_t mask[18] = { 0 };
    int n = 0, x0 = OSD_CELL_W, x1 = -1, y0 = OSD_CELL_H, y1 = -1;
    for (int by = 0; by < 18; by++)
        for (int bx = 0; bx < 12; bx++) {
            int lit = 0;
            for (int dy = 0; dy < 3; dy++) {
                const int y = by * 3 + dy;
                const uint8_t *p = bgra + (size_t)y * (size_t)stride + (size_t)bx * 12;
                for (int dx = 0; dx < 3; dx++, p += 4) {
                    if (p[0] <= LIT || p[1] <= LIT || p[2] <= LIT || p[3] <= LIT) continue;
                    const int x = bx * 3 + dx;
                    lit++;
                    if (x < x0) x0 = x;
                    if (x > x1) x1 = x;
                    if (y < y0) y0 = y;
                    if (y > y1) y1 = y;
                }
            }
            n += lit;
            if (lit >= 5) mask[by] |= (uint16_t)(1u << (11 - bx));
        }
    if (n < 4) return OSD_BLANK;
    const int w = x1 - x0 + 1, h = y1 - y0 + 1, mid = (y0 + y1) / 2;
    /* too thin for the blocks: by their size and place */
    if (h <= 5 && w >= 8 && mid >= 20 && mid <= 34) return OSD_MINUS;
    if (w <= 6 && h <= 7 && mid >= 30) return OSD_DOT;
    int best = 999, next = 999, at = -1;
    for (int g = 0; g < 12; g++) {
        int d = 0;
        for (int y = 0; y < 18; y++) d += __builtin_popcount((unsigned)(mask[y] ^ OSD_GLYPHS[g][y]));
        if (d < best) { next = best; best = d; at = g; }
        else if (d < next) next = d;
    }
    if (best > MATCH_MAX || next - best < MATCH_LEAD) return OSD_OTHER;
    return at < 10 ? '0' + at : at == 10 ? OSD_ROLL : OSD_PITCH;
}

static int digit(char c) { return c >= '0' && c <= '9'; }

int osd_heading(const char *c) {
    if (!digit(c[0]) || !digit(c[1]) || !digit(c[2])) return -1;
    const int v = (c[0] - '0') * 100 + (c[1] - '0') * 10 + (c[2] - '0');
    return v < 360 ? v : -1;
}

int osd_angle(const char *c, int *tenths) {
    if (c[0] != OSD_BLANK && c[0] != OSD_MINUS) return -1;
    if (!digit(c[1]) || !digit(c[2])) return -1;
    int v = (c[1] - '0') * 10 + (c[2] - '0'), at = 3;
    if (digit(c[3])) { v = v * 10 + (c[3] - '0'); at = 4; }
    if (c[at] != OSD_DOT || !digit(c[at + 1])) return -1;
    v = v * 10 + (c[at + 1] - '0');
    if (v > 1800) return -1;
    *tenths = c[0] == OSD_MINUS ? -v : v;
    return 0;
}

static int find_symbol(const char *grid, int sym, osd_pos *out) {
    int tenths;
    for (int r = 0; r < OSD_ROWS; r++)
        for (int c = 0; c + OSD_VALUE_CELLS < OSD_COLS; c++)
            if (grid[r * OSD_COLS + c] == sym && osd_angle(grid + r * OSD_COLS + c + 1, &tenths) == 0) {
                *out = (osd_pos){ r, c };
                return 0;
            }
    return -1;
}

int osd_find(const char *grid, osd_layout *out, const char **missing) {
    if (find_symbol(grid, OSD_ROLL, &out->roll) < 0) { *missing = "roll angle"; return -1; }
    if (find_symbol(grid, OSD_PITCH, &out->pitch) < 0) { *missing = "pitch angle"; return -1; }
    int best = -1;
    for (int r = 0; r < OSD_ROWS; r++)
        for (int c = 0; c + 3 < OSD_COLS; c++) {
            const char *p = grid + r * OSD_COLS + c;
            /* other elements also end in digits (mAh drawn, a timer): theirs go on, or have no symbol before */
            if (p[0] != OSD_OTHER || osd_heading(p + 1) < 0 || (c + 4 < OSD_COLS && p[4] != OSD_BLANK)) continue;
            const int far = abs(r - out->roll.row) * 4 + abs(c - out->roll.col);
            if (best < 0 || far < best) { best = far; out->heading = (osd_pos){ r, c }; }
        }
    if (best < 0) { *missing = "numerical heading"; return -1; }
    return 0;
}
