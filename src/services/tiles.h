/* tiles.h — tiles on the text layer (Step 9e, option A; Tim 2026-12-16).
 *
 * A tile is an 8x8 character of the user's own (DEFTILE), placed in a
 * cell of the text layer's grid with a foreground and background colour
 * (SETTILE), over the turtle drawing: colour 0 is transparent. Tiles 1-32
 * are character codes 128-159, which the ISO font doesn't print, so text
 * is never disturbed.
 *
 * The grid is the cells above the text strip: 40 x 25 in the 320x240
 * screen. A copy of it (tile and colour per cell) is kept in RAM bank 5
 * (TS_* below, after the motion and WHEN tables), so the tiles come back
 * after TEXTSCREEN or the 640x480 mode (where they aren't shown) and
 * TILE and WHEN [ontile ...] read them without VERA.
 *
 * Code bank BANK_WHEN (17): services/tiles.c. The console (x16/
 * console.c) calls tiles_redraw through far.c when the graphics part of
 * the text layer comes back.
 */
#ifndef SERVICES_TILES_H
#define SERVICES_TILES_H

#include <stdbool.h>
#include <stdint.h>

#define TILES     32            /* tiles 1..TILES */
#define TILE_CODE 127           /* tile n is character TILE_CODE + n */
#define TILE_COLS 40            /* the grid: cells above the text strip */
#define TILE_ROWS 25
/* bank 5 offsets of the copy (motion.h's table ends at $820) */
#define TS_TILE   0x900         /* [TILE_COLS * TILE_ROWS] tile, 0 none */
#define TS_COLOR  0xD00         /* [...] colours: background << 4 | foreground */
#define TS_END    (TS_COLOR + TILE_COLS * TILE_ROWS)

/* the tiles drawn again from the copy, if the grid is showing (far.c) */
void tiles_redraw(void);
/* the tile in cell (col, row), 0 if none or outside the grid
   (WHEN [ontile ...]; from bank 17) */
uint8_t tile_at(int16_t col, int16_t row);

#endif
