/* hires.h — hal/hires.c's routines (GFX_HIRES), called by each
   platform's gfx_* routines in that mode and by its gfx_set_mode. X16:
   code bank 15; call them through the resident stubs in x16/gfx.c. */
#ifndef HAL_HIRES_H
#define HAL_HIRES_H

#include <stdbool.h>
#include <stdint.h>

/* entry points into bank 15 must stay there: never inlined into a
   caller elsewhere (link-time optimisation would copy them out) */
#define HIRES_ENTRY __attribute__((noinline))

HIRES_ENTRY void hires_clear(uint8_t c);
HIRES_ENTRY void hires_plot(int16_t x, int16_t y, uint8_t c);
HIRES_ENTRY void hires_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t c);
HIRES_ENTRY uint8_t hires_read(int16_t x, int16_t y);
HIRES_ENTRY void hires_span(int16_t x0, int16_t x1, int16_t y, uint8_t c);
HIRES_ENTRY uint16_t hires_scan(int16_t x, int16_t end, int16_t y, uint8_t c, bool want);
HIRES_ENTRY bool hires_leaves(uint8_t c, uint8_t old);
HIRES_ENTRY bool hires_solid(uint8_t c);
HIRES_ENTRY void hires_begin(bool on);   /* GFX_HIRES starts / ends: palette 240-243 */
HIRES_ENTRY void hires_colors(const uint8_t c[4]);
HIRES_ENTRY void hires_dither(bool on);

#endif
