/* hires_io.h — the few platform routines hal/hires.c draws through:
 * video memory as a stream of bytes, and the palette.
 *
 *   vr_seek(a, step)  point at VRAM byte a; each vr_get / vr_put then
 *                     moves by step (VR_NEXT, VR_STAY, VR_BACK)
 *   vr_get, vr_put    read / write the byte there
 *   pal_get, pal_set  palette entry i as 12-bit 0xRGB
 *
 * X16: VERA's data port 0 (its auto-increment) and palette RAM at
 * $1FA00. Host: hal_host.c's arrays, which stand in for them. A port to
 * another machine supplies these and gets hi-res drawing as is.
 */
#ifndef HAL_HIRES_IO_H
#define HAL_HIRES_IO_H

#include <stdint.h>

#if defined(HAL_X16)
#include "x16/vera.h"
#define VR_NEXT VERA_INC_1
#define VR_STAY VERA_INC_0
#define VR_BACK VERA_DEC_1
#define VRAM_PALETTE 0x1FA00UL
static inline void vr_seek(uint32_t a, uint8_t step) { vera_addr0(a, step); }
static inline uint8_t vr_get(void) { return VERA.data0; }
static inline void vr_put(uint8_t v) { VERA.data0 = v; }
static inline uint16_t pal_get(uint8_t i)
{
    vera_addr0(VRAM_PALETTE + 2u * i, VERA_INC_1);
    uint8_t gb = VERA.data0;
    return (uint16_t)((uint16_t)VERA.data0 << 8 | gb);
}
static inline void pal_set(uint8_t i, uint16_t rgb)
{
    vera_addr0(VRAM_PALETTE + 2u * i, VERA_INC_1);
    VERA.data0 = (uint8_t)rgb;          /* green, blue */
    VERA.data0 = (uint8_t)(rgb >> 8);   /* red */
}
#else
#define VR_NEXT 1
#define VR_STAY 0
#define VR_BACK 0xFF
extern uint8_t hal_host_vram[];   /* GFX_BYTES */
extern uint16_t hal_host_pal[256];
extern uint32_t hal_host_vr;      /* vr_seek's place and step */
extern int8_t hal_host_vr_step;
static inline void vr_seek(uint32_t a, uint8_t step)
{
    hal_host_vr = a;
    hal_host_vr_step = (int8_t)step;
}
static inline uint8_t vr_get(void)
{
    uint8_t v = hal_host_vram[hal_host_vr];
    hal_host_vr += (uint32_t)(int32_t)hal_host_vr_step;
    return v;
}
static inline void vr_put(uint8_t v)
{
    hal_host_vram[hal_host_vr] = v;
    hal_host_vr += (uint32_t)(int32_t)hal_host_vr_step;
}
static inline uint16_t pal_get(uint8_t i) { return hal_host_pal[i]; }
static inline void pal_set(uint8_t i, uint16_t rgb) { hal_host_pal[i] = rgb; }
#endif

#endif
