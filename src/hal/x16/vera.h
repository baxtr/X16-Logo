/* vera.h — small VERA helpers shared by the X16 HAL modules. */
#ifndef X16_VERA_H
#define X16_VERA_H

#include <cx16.h>
#include <stdint.h>

/* VRAM layout (see docs/PLAN.md section 5):
   $00000-$12BFF  the bitmap
   $13000-$130FF  the KERNAL's mouse pointer image (sprite 0's, mouse_config)
   $13100-$139FF  the triangle's 18 headings (4 bpp)
   $13A00-$142FF  turtle shapes 1-9 (8 bpp, 256 bytes each; PUTSH)
   $14400-$183FF  the editor's screen (edscreen.c)
   $18400-$195FF  the turtle's 36 headings (4 bpp)
   $19600-$1ACFF  turtle shapes 10-32
   $1B000-$1F7FF  the KERNAL's text screen and character set */
#define VRAM_BITMAP     0x00000UL   /* 320x240x8bpp = 0x12C00 bytes        */
#define VRAM_TURTLE     0x18400UL   /* turtle sprite images (32-byte align);
                                       not $13000, the mouse pointer's */
#define VRAM_TRIANGLE   0x13100UL   /* the triangle's images                */
#define VRAM_SHAPES_A   0x13A00UL   /* shapes 1-9 (just fit below $14400);  */
#define VRAM_SHAPES_B   0x19600UL   /* shapes 10-32; both 256-byte aligned  */
                                    /* (gfx.c shape_row_addr relies on it)  */
#define SHAPES_IN_A     9
#define VRAM_PSG        0x1F9C0UL   /* PSG registers, 4 bytes per voice     */
#define VRAM_SPRATTR    0x1FC00UL   /* sprite attributes, 8 bytes each      */

/* Point data port 0 at a VRAM address with the given increment setting. */
static inline void vera_addr0(uint32_t addr, uint8_t incr)
{
    VERA.control = 0; /* ADDRSEL = 0 */
    VERA.address = (uint16_t)addr;
    VERA.address_hi = (uint8_t)((addr >> 16) & 1) | incr;
}

#endif
