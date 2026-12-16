/* edbuf.h — the editor's text in banked RAM (edbuf.c).
 *
 * Scales with stack_banks (stack.c):
 *   ed_banks == 5 (128 KB+): 32 KB text + 8 KB clipboard
 *   ed_banks == 2 (96 KB):   12 KB text + 4 KB clipboard
 */
#ifndef EDBUF_H
#define EDBUF_H

#include <stdint.h>

extern uint8_t  ed_banks;
#define ED_BANKS     ed_banks
#define ED_SIZE      ((uint16_t)(ed_banks == 5 ? 4u * 8192u - 1u : 12287u))
#define ED_CLIP      ((uint16_t)(ed_banks == 5 ? 4u * 8192u : 12288u))
#define ED_CLIP_SIZE ((uint16_t)(ed_banks == 5 ? 8192u : 4096u))

extern uint16_t ed_gs, ed_ge;   /* gap start (the cursor), gap end */

void    edbuf_open(void);       /* an empty text, cursor at the start */
uint8_t eb_get(uint16_t i);     /* raw byte i of the buffer */
void    eb_set(uint16_t i, uint8_t c);
void    ed_putc(char c);        /* insert at the cursor */

#endif
