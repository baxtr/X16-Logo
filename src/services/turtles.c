/* turtles.c — several turtles (Step 8c): where the turtles that aren't
   current keep their state, and swapping one in. Code bank BANK_TURTLES
   (14); see turtle.h for the model.

   The stored states live in PINNED_BANK (at offset TS_SLOTS, 512 bytes)
   so code bank 14 stays pure read-only and demand-pageable. Accessed
   through mt_xfer (resident). The current turtle's state is turtle_cur
   (turtle.c, resident), which the engine in bank 4 uses directly. */
#if defined(HAL_X16)
#pragma clang section text = ".bank14.text" rodata = ".bank14.rodata"
#endif

#include "core/bank.h"
#include "services/turtle.h"
#include "services/motion.h"

static void slot_get(uint8_t idx, struct turtle_state *out)
{
    mt_xfer(0xFF, (uint16_t)(TS_SLOTS + (uint16_t)idx * sizeof(*out)),
            (uint8_t)sizeof(*out), (uint8_t *)out, MT_READ);
}

static void slot_put(uint8_t idx, const struct turtle_state *in)
{
    mt_xfer(0xFF, (uint16_t)(TS_SLOTS + (uint16_t)idx * sizeof(*in)),
            (uint8_t)sizeof(*in), (uint8_t *)in, MT_WRITE);
}

uint8_t turtle_num = 1;
uint8_t told[TURTLES] = {1}, told_n = 1;
bool told_list;
uint8_t turtle_each_i;
static uint32_t ever_told = 1;   /* bit n-1: turtle n has been told */

/* At start-up, after turtle_init has set up turtle 1 (current): the
   others at home, heading 0, pen down in colour 1, hidden until first
   told (TELL shows them, as Atari Logo does). */
BANKED_ENTRY void turtles_init_impl(void)
{
    struct turtle_state t;
    t.x = t.y = t.h = 0;
    t.pen = true;
    t.shown = false;
    t.color = 1;
    t.shape = 0;
    for (uint8_t i = 1; i < TURTLES; ++i)
        slot_put(i, &t);
    turtle_num = 1;
    told[0] = 1;
    told_n = 1;
    told_list = false;
    ever_told = 1;
    /* every PUTSH shape blank (transparent) */
    static const uint8_t blank[16];
    for (uint8_t s = 1; s <= SPR_SHAPES; ++s)
        for (uint8_t r = 0; r < 16; ++r)
            spr_shape_put_row(s, r, blank);
}

/* TELL: turtles n (told_n of them, 1..TURTLES) take the commands from
   now on. With show (TELL itself), one told for the first time appears,
   at home (Atari Logo's rule): it has never been current, so it is
   still there, in a slot. */
void turtles_tell(const uint8_t *n, uint8_t count, bool is_list, bool show)
{
    for (uint8_t i = 0; i < count; ++i) {
        uint32_t bit = (uint32_t)1 << (n[i] - 1);
        if (show && !(ever_told & bit)) {
            ever_told |= bit;
            struct turtle_state t;
            slot_get((uint8_t)(n[i] - 1), &t);
            t.shown = true;
            slot_put((uint8_t)(n[i] - 1), &t);
            spr_set(n[i], (int16_t)(gfx_width() / 2), (int16_t)(gfx_height() / 2), 0, true);
        }
        told[i] = n[i];
    }
    told_n = count;
    told_list = is_list;
}

/* SETRES: every turtle home and heading 0 (the turtle field changed
   size), its sprite moved there; pens and shapes stay */
void turtles_home_all(void)
{
    motion_stop_all();   /* the screen changes size under moving turtles */
    int16_t cx = (int16_t)(gfx_width() / 2), cy = (int16_t)(gfx_height() / 2);
    for (uint8_t n = 1; n <= TURTLES; ++n) {
        struct turtle_state tmp;
        struct turtle_state *t;
        if (n == turtle_num) {
            t = &turtle_cur;
        } else {
            slot_get((uint8_t)(n - 1), &tmp);
            t = &tmp;
        }
        t->x = t->y = t->h = 0;
        if (t->shown) {
            uint8_t k = t->shape == SHAPE_TRIANGLE ? SPR_IMG_TRIANGLE
                        : t->shape                 ? (uint8_t)(SPR_IMG_SHAPE - 1 + t->shape)
                                                   : 0;
            spr_set(n, cx, cy, k, true);
        }
        if (n != turtle_num)
            slot_put((uint8_t)(n - 1), t);
    }
}

/* make turtle n (1..TURTLES) current: the current one goes back to its
   slot and n's state becomes turtle_cur */
BANKED_ENTRY void turtle_select_impl(uint8_t n)
{
    slot_put((uint8_t)(turtle_num - 1), &turtle_cur);
    slot_get((uint8_t)(n - 1), &turtle_cur);
    turtle_num = n;
}
