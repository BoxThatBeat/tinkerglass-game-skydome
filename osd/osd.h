// SPDX-License-Identifier: AGPL-3.0-or-later
/* Reading a Betaflight OSD off the goggles' UI picture: the heading, roll angle and pitch angle elements.
 * The OSD is a grid of 53x20 cells of 36x54 pixels; each element is a symbol's cell and its number's cells
 * to the right. Nothing here touches the goggles: the caller hands in pixels. */
#ifndef SKY_OSD_H
#define SKY_OSD_H

#include <stdint.h>

#define OSD_CELL_W 36
#define OSD_CELL_H 54
#define OSD_X0 6            /* 53 cells are 1908 of the 1920 pixels: centred */
#define OSD_COLS 53
#define OSD_ROWS 20
#define OSD_VALUE_CELLS 6   /* after a symbol: sign, up to three digits, point, digit */

/* A cell's character: '0'..'9', or one of these. */
enum { OSD_BLANK = ' ', OSD_MINUS = '-', OSD_DOT = '.', OSD_ROLL = 'R', OSD_PITCH = 'P', OSD_OTHER = '?' };

/* One cell, OSD_CELL_W x OSD_CELL_H pixels of BGRA with `stride` bytes a line. */
int osd_cell(const uint8_t *bgra, int stride);

typedef struct { int row, col; } osd_pos;           /* a symbol's cell */
typedef struct { osd_pos heading, roll, pitch; } osd_layout;

/* Where the three elements are, from the characters of the whole grid (OSD_ROWS x OSD_COLS, row by row).
 * The heading's symbol turns with the heading, so it is found as the unknown symbol before three digits that
 * is nearest to the roll's. 0, or -1 with *missing naming what is not there ("roll angle", ...). */
int osd_find(const char *grid, osd_layout *out, const char **missing);

/* A heading in degrees from its three cells; -1: not a heading. */
int osd_heading(const char *cells);
/* An angle in tenths of a degree from its OSD_VALUE_CELLS cells, as "-00.6", " 02.0" or " 111.8"; 0, or -1. */
int osd_angle(const char *cells, int *tenths);

#endif
