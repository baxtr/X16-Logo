/*
 * edbuf.c — the editor's text, in banked RAM (resident).
 *
 * EDIT borrows the top ED_BANKS banks of the evaluator stack (memmap.h):
 * the stack fills from its first bank up, and EDIT runs at the prompt
 * or in a shallow program, so those banks are free while it runs (EDIT
 * checks; edbuf_open). Nothing is kept there between EDITs.
 *
 * The text is a gap buffer of ED_SIZE bytes (4 banks): the characters
 * before the cursor at [0, ed_gs), those after it at [ed_ge, ED_SIZE),
 * free space between. The 5th bank, from ED_CLIP, is the clipboard (F4
 * cut, F6 copy, F8 paste: editor.c). Typing writes at ed_gs; moving the cursor moves characters
 * across the gap one at a time.
 *
 * These are resident because they switch RAM banks to reach the text
 * and must put the caller's bank back (core/bank.h rule 3): the editor
 * itself (editor.c) runs from a code bank. ed_putc lets console output
 * (PO, while EDIT fills the buffer) be typed into the text.
 */
#include "core/memmap.h"
#include "core/stack.h"
#include "hal/hal.h"
#include "services/edbuf.h"

uint8_t  ed_banks = 2;
uint16_t ed_gs, ed_ge;   /* the gap */

static uint8_t ed_bank0;

static volatile uint8_t *at(uint16_t i)
{
    mem_bank_set((uint8_t)(ed_bank0 + (i >> 13)));
    return &MEM_WINDOW[i & (BANK_SIZE - 1)];
}

__attribute__((noinline)) uint8_t eb_get(uint16_t i)
{
    uint8_t saved = mem_bank_get();
    uint8_t c = *at(i);
    mem_bank_set(saved);
    return c;
}

__attribute__((noinline)) void eb_set(uint16_t i, uint8_t c)
{
    uint8_t saved = mem_bank_get();
    *at(i) = c;
    mem_bank_set(saved);
}

void edbuf_open(void)
{
    ed_bank0 = (uint8_t)(STACK_BANK0 + stack_banks - ED_BANKS);
    ed_gs = 0;
    ed_ge = ED_SIZE;
}

/* typed into the text at the cursor (PO's output while EDIT fills it);
   a full buffer drops the rest (editor.c checks before opening) */
void ed_putc(char c)
{
    if (ed_gs < ed_ge)
        eb_set(ed_gs++, (uint8_t)c);
}
