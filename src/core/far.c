/*
 * far.c — resident entry points into banked code (see bank.h).
 * Each wrapper maps in the callee's bank, calls it, and restores the
 * caller's bank. They must stay out of line so they remain resident.
 */
#include "core/bank.h"
#include "core/eval.h"
#include "core/evalint.h"
#include "core/heap.h"
#include "core/number.h"
#include "core/parse.h"
#include "core/printer.h"
#include "core/reader.h"
#include "core/repl.h"
#include "prims/prims.h"
#include "services/turtle.h"
#include "services/motion.h"
#include "services/editor.h"

obj  treeify_list_impl(obj list);
obj  proc_cache_impl(obj proc);
void repl_run_impl(void);

__attribute__((noinline)) obj treeify_list(obj list)
{
    PROF(treeify);
    return FAR(BANK_FRONT, treeify_list_impl(list));
}

__attribute__((noinline)) obj proc_cache(obj proc)
{
    return FAR(BANK_FRONT, proc_cache_impl(proc));
}

__attribute__((noinline)) void repl_run(void) { FARV(BANK_REPL, repl_run_impl()); }

/* front end (bank 1) entry points used by the REPL (bank 7) */
int8_t reader_parse_impl(const char *s, uint16_t len, bool more, obj *out);
void   proc_define_impl(obj name, obj formals, obj lines);
__attribute__((noinline)) int8_t reader_parse(const char *s, uint16_t len, bool more, obj *out)
{
    return FAR(BANK_FRONT, reader_parse_impl(s, len, more, out));
}
__attribute__((noinline)) void proc_define(obj name, obj formals, obj lines)
{
    FARV(BANK_DEFINE, proc_define_impl(name, formals, lines));
}

void turtle_start_impl(void);
void turtles_init_impl(void);
__attribute__((noinline)) void turtle_start(void)
{
    FARV(BANK_TURTLE, turtle_start_impl());
    FARV(BANK_TURTLES, turtles_init_impl());
}

void turtles_set_impl(obj x, bool show);
__attribute__((noinline)) void turtles_set(obj x, bool show) { FARV(BANK_TURTLES, turtles_set_impl(x, show)); }
obj p_who(void);
__attribute__((noinline)) obj turtles_who(void) { return FAR(BANK_TURTLES, p_who()); }

/* the turtle-free drawing commands (prims/draw.c, bank 14) reach the
   pixel reader and FILL's flood (bank 13) through these */
__attribute__((noinline)) uint8_t gfx_read_far(int16_t x, int16_t y)
{
    return FAR(BANK_GRAPHICS2, gfx_read(x, y));
}
void fill_at_impl(int16_t x, int16_t y, uint8_t pen);
__attribute__((noinline)) void fill_at(int16_t x, int16_t y, uint8_t pen)
{
    FARV(BANK_GRAPHICS2, fill_at_impl(x, y, pen));
}

uint8_t shape_arg_impl(obj x);
__attribute__((noinline)) uint8_t shape_arg(obj x) { return FAR(BANK_TURTLES, shape_arg_impl(x)); }
obj shape_obj_impl(uint8_t s);
__attribute__((noinline)) obj shape_obj(uint8_t s) { return FAR(BANK_TURTLES, shape_obj_impl(s)); }

void turtle_resize_impl(void);
__attribute__((noinline)) void turtle_resize(void) { FARV(BANK_TURTLE, turtle_resize_impl()); }

/* turtles that move by themselves (services/motion.h) */
void motion_set_impl(uint8_t i, fix16 vx, fix16 vy, bool follow);
__attribute__((noinline)) void motion_set(uint8_t i, fix16 vx, fix16 vy, bool follow)
{
    FARV(BANK_MOTION, motion_set_impl(i, vx, vy, follow));
}
void motion_screen_impl(void);
__attribute__((noinline)) void motion_screen(void) { FARV(BANK_MOTION, motion_screen_impl()); }
void motion_stop_all_impl(void);
__attribute__((noinline)) void motion_stop_all(void) { FARV(BANK_MOTION, motion_stop_all_impl()); }
void motion_drain_impl(void);
__attribute__((noinline)) void motion_drain(void) { FARV(BANK_MOTION, motion_drain_impl()); }
void turtle_aim_impl(fix16 s, fix16 *vx, fix16 *vy);
__attribute__((noinline)) void turtle_aim(fix16 s, fix16 *vx, fix16 *vy)
{
    FARV(BANK_TURTLE, turtle_aim_impl(s, vx, vy));
}
void turtle_trail_impl(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t c);
__attribute__((noinline)) void turtle_trail(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t c)
{
    FARV(BANK_LINES, turtle_trail_impl(x0, y0, x1, y1, c));
}
void tiles_redraw_impl(void);
__attribute__((noinline)) void tiles_redraw(void) { FARV(BANK_WHEN, tiles_redraw_impl()); }
bool when_poll_impl(bool at_prompt);
__attribute__((noinline)) bool when_poll(bool at_prompt) { return FAR(BANK_WHEN, when_poll_impl(at_prompt)); }
obj when_take_impl(void);
__attribute__((noinline)) obj when_take(void) { return FAR(BANK_WHEN, when_take_impl()); }
void turtle_motion_push_impl(bool force);
__attribute__((noinline)) void turtle_motion_push(bool force)
{
    FARV(BANK_TURTLE, turtle_motion_push_impl(force));
}
void turtle_line_impl(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t c, uint8_t how);
__attribute__((noinline)) void turtle_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t c,
                                           uint8_t how)
{
    FARV(BANK_LINES, turtle_line_impl(x0, y0, x1, y1, c, how));
}

void turtle_select_impl(uint8_t n);
__attribute__((noinline)) void turtle_select(uint8_t n) { FARV(BANK_TURTLES, turtle_select_impl(n)); }

/* the first told turtle current, for code that uses "the" turtle
   (FILL, LABEL, FILLED) after a per-turtle primitive left another */
static __attribute__((noinline)) void turtle_first(void)
{
    if (turtle_num != told[0])
        turtle_select(told[0]);
}

/* arrays (prims/array.c): element access for the printer, and array
   literals for the reader */
obj array_item_impl(obj arr, uint16_t i);
obj list_to_array_impl(obj list, int16_t origin);
__attribute__((noinline)) obj array_item(obj arr, uint16_t i)
{
    return FAR(BANK_DATA2, array_item_impl(arr, i));
}
__attribute__((noinline)) obj list_to_array(obj list, int16_t origin)
{
    return FAR(BANK_DATA2, list_to_array_impl(list, origin));
}

obj vararg_setup_impl(obj proc);
__attribute__((noinline)) obj vararg_setup(obj proc)
{
    return FAR(BANK_LOOPS, vararg_setup_impl(proc));
}

/* library autoload (repl.c): the procedure for word, or NIL */
obj autoload_impl(obj word);
__attribute__((noinline)) obj proc_autoload(obj word)
{
    return FAR(BANK_REPL, autoload_impl(word));
}

/* numbers to and from text (numtext.c) */
bool    num_parse_impl(const char *s, uint8_t len, num *out);
uint8_t num_format_impl(const num *n, char *buf);
__attribute__((noinline)) bool num_parse(const char *s, uint8_t len, num *out)
{
    return FAR(BANK_CONTROL, num_parse_impl(s, len, out));
}
__attribute__((noinline)) uint8_t num_format(const num *n, char *buf)
{
    return FAR(BANK_CONTROL, num_format_impl(n, buf));
}

void print_obj_impl(obj o, bool brackets, putc_fn put);
__attribute__((noinline)) void print_obj(obj o, bool brackets, putc_fn put)
{
    FARV(BANK_DATA2, print_obj_impl(o, brackets, put));
}

uint8_t loop_start_impl(uint8_t ctl);
uint8_t loop_step_impl(obj v);
__attribute__((noinline)) uint8_t loop_start(uint8_t ctl)
{
    return FAR(BANK_LOOPS, loop_start_impl(ctl));
}
__attribute__((noinline)) uint8_t loop_step(obj v) { return FAR(BANK_LOOPS, loop_step_impl(v)); }

/* CATCH, THROW, CATCH "ERROR, unwinding (core/unwind.c, bank 9) */
void catch_start_impl(void);
void unwind_to_impl(uint16_t limit);
bool throw_find_impl(void);
bool catch_error_impl(void);
bool catch_wanted_impl(void);
bool test_get_impl(void);   /* prims/control.c */
/* EDIT (repl.c p_dotedit): filling the text (listing.c, bank 12), the
   editor itself (services/editor.c, bank 11) */
void edit_fill_impl(obj x);
__attribute__((noinline)) void edit_fill(obj x) { FARV(BANK_WORKSPACE, edit_fill_impl(x)); }
__attribute__((noinline)) bool edit_run(const char *msg) { return FAR(BANK_SOUND, ed_run(msg)); }
__attribute__((noinline)) void edit_start(void) { FARV(BANK_SOUND, ed_start()); }
__attribute__((noinline)) bool edit_room(void) { return FAR(BANK_SOUND, ed_room()); }
__attribute__((noinline)) void edit_rewind(void) { FARV(BANK_SOUND, ed_rewind()); }
__attribute__((noinline)) int edit_readline(char *buf, uint16_t max)
{
    return FAR(BANK_SOUND, ed_readline(buf, max));
}

void turtle_outline_impl(uint16_t base, uint16_t n);
__attribute__((noinline)) void turtle_outline(uint16_t base, uint16_t n)
{
    turtle_first();
    FARV(BANK_LINES, turtle_outline_impl(base, n));
}

bool turtle_where_impl(int16_t *x, int16_t *y, uint8_t *pen);
__attribute__((noinline)) bool turtle_pixel(int16_t *x, int16_t *y, uint8_t *pen)
{
    turtle_first();
    return FAR(BANK_TURTLE, turtle_where_impl(x, y, pen));
}

void logo_setup_impl(void);
__attribute__((noinline)) void logo_setup(void) { FARV(BANK_SETUP, logo_setup_impl()); }

/* error messages: the rare parts, in bank 9 (unwind.c) */
obj  err_where_impl(obj where);
void err_obj_impl(obj o);
void err_prim_name_impl(void);
__attribute__((noinline)) obj err_where(obj where) { return FAR(BANK_CONTROL, err_where_impl(where)); }
__attribute__((noinline)) void err_obj(obj o) { FARV(BANK_CONTROL, err_obj_impl(o)); }
__attribute__((noinline)) void err_prim_name(void) { FARV(BANK_CONTROL, err_prim_name_impl()); }

void check_redefine_impl(obj name, obj bind);
__attribute__((noinline)) void check_redefine(obj name, obj bind)
{
    FARV(BANK_WORKSPACE, check_redefine_impl(name, bind));
}
__attribute__((noinline)) bool test_get(void) { return FAR(BANK_CONTROL, test_get_impl()); }
__attribute__((noinline)) void catch_start(void) { FARV(BANK_CONTROL, catch_start_impl()); }
__attribute__((noinline)) void unwind_to(uint16_t limit) { FARV(BANK_CONTROL, unwind_to_impl(limit)); }
__attribute__((noinline)) bool throw_find(void) { return FAR(BANK_CONTROL, throw_find_impl()); }
__attribute__((noinline)) bool catch_error(void) { return FAR(BANK_CONTROL, catch_error_impl()); }
__attribute__((noinline)) bool catch_wanted(void) { return FAR(BANK_CONTROL, catch_wanted_impl()); }

obj template_setup_impl(bool is_apply);
__attribute__((noinline)) obj template_setup(bool is_apply)
{
    return FAR(BANK_LOOPS, template_setup_impl(is_apply));
}

/* A per-turtle primitive (TRT in prims.def): run it for each told
   turtle in turn, each made current first. A command runs for all; an
   operation gives the first turtle's value (and stops there). */
static __attribute__((noinline)) obj turtle_each(const struct prim *p, uint8_t bank)
{
    (void)bank;   /* the host's FAR ignores banks */
    obj r = NOVALUE;
    for (turtle_each_i = 0; turtle_each_i < told_n; ++turtle_each_i) {
        uint8_t n = told[turtle_each_i];
        if (n != turtle_num)
            turtle_select(n);
        r = FAR(bank, p->fn());
        if (r != NOVALUE)
            break;
    }
    turtle_each_i = 0;
    return r;
}

__attribute__((noinline)) obj prim_call(const struct prim *p)
{
    PROF(prim);
    if (p->bank == BANK_TURTLE_EACH)
        return turtle_each(p, BANK_TURTLE);
    if (p->bank == BANK_MOTION_EACH)
        return turtle_each(p, BANK_MOTION);
    if (p->bank == BANK_PRIM_17)
        return FAR(BANK_WHEN, p->fn());
    return FAR(p->bank, p->fn());
}
