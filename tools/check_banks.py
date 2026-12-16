#!/usr/bin/env python3
"""check_banks.py OBJDUMP LOGO.PRG.elf

Checks the banking rules in core/bank.h on the linked X16 program:
  - resident code only calls into $A000-$BFFF from the FAR wrappers
    (functions listed in ALLOWED),
  - code in bank N only calls addresses that belong to bank N, and
  - banked code never writes the RAM bank register ($00) itself.
Exits non-zero and lists offending call sites otherwise.

Also reports the room left for the C soft stack, which grows down from
__stack ($9F00, logo.ld) towards the end of resident variables, and fails
below STACK_MIN bytes: resident growth eats it silently otherwise.
"""
import re
import subprocess
import sys

ALLOWED = {"treeify_list", "proc_cache", "repl_run", "prim_call", "turtle_start",
           "array_item", "list_to_array", "reader_parse", "proc_define",
           "template_setup", "print_obj",
           "loop_start", "loop_step",
           "num_parse", "num_format",
           "proc_autoload", "vararg_setup",
           "test_get", "catch_start", "unwind_to", "throw_find", "catch_error", "catch_wanted",
           "err_stopped", "snd_shutdown_x16", "check_redefine",
           "hal_fopen", "hal_freadline", "hal_fclose", "hal_fgetc",
           "hal_dir_open", "hal_dir_next", "hal_dir_close",
           "logo_setup", "err_where", "err_obj", "err_prim_name",
           "turtle_pixel", "turtle_select", "turtle_each", "turtle_resize",
           "hi_clear", "hi_read", "hi_span", "hi_scan", "hi_leaves", "hi_solid", "gfx_plot", "gfx_line",
           "gfx_set_mode", "gfx_hires_colors", "gfx_dither", "turtles_set", "turtles_who", "shape_arg", "shape_obj", "gfx_read_far", "fill_at", "mouse_start", "turtle_outline", "edit_fill", "edit_run", "edit_start", "edit_room", "edit_rewind", "edit_readline",
           "test_reports",   # the test build's end-of-run reports (main.c)
           # Step 9, turtle motion (services/motion.h)
           "motion_set", "motion_screen", "motion_stop_all", "motion_drain", "motion_irq_start",
           "turtle_aim", "turtle_trail", "turtle_line", "turtle_motion_push",
           "when_poll", "when_take", "tiles_redraw",
           "vs_irq",  # vs_irq: the 60 Hz dispatcher's entry (src/hal/x16/vsync.s)
           "motion_task"}  # bank 5; vs_irq maps the bank first (x16/motion.s)
# functions whose address is taken into the primitive table are called
# through prim_call; anything else in a bank must be reached the same way

CALL = re.compile(r"^\s*([0-9a-f]+):.*\t(jsr|jmp)\s+\$([0-9a-f]{4})")
# a store to $00 (RAM_BANK) from banked code would unmap the running code
BANKWRITE = re.compile(r"^\s*([0-9a-f]+):.*\t(sta|stx|sty|stz|inc|dec)\s+\$0\b(?!x)")
STACK_TOP = 0x9F00   # __stack in src/hal/x16/logo.ld
STACK_MIN = 1024     # parser, printer and EQUALP recurse on this stack
HDR = re.compile(r"^\s*\d+\s+(\S+)\s+([0-9a-f]+)\s+([0-9a-f]+)\s")
FUNC = re.compile(r"^([0-9a-f]+) <(.+)>:$")
SECTION = re.compile(r"^Disassembly of section (\S+):")


def main():
    objdump, elf = sys.argv[1], sys.argv[2]
    out = subprocess.run([objdump, "-d", "--no-show-raw-insn", elf],
                         capture_output=True, text=True, check=True).stdout

    # Every bank's code sits at $A000-$BFFF, so an address alone can't
    # say which bank it is in (objdump even names such addresses after
    # bank 1's symbols). What can be checked: a jsr lands on a function
    # start of the caller's own bank, and any jsr/jmp lands inside the
    # caller's bank's code (below $A000 + its size). A call to another
    # bank whose address happens to match passes; keep rule 4 of bank.h.
    hdr = subprocess.run([objdump, "-h", elf], capture_output=True, text=True,
                         check=True).stdout
    bank_end = {}
    for line in hdr.splitlines():
        m = HDR.match(line)
        if m and m.group(1).startswith(".bank"):
            bank_end[m.group(1)] = int(m.group(3), 16) + int(m.group(2), 16)

    # first pass: address ranges of each bank's functions
    bank_funcs = {}
    section = None
    for line in out.splitlines():
        m = SECTION.match(line)
        if m:
            section = m.group(1)
            continue
        m = FUNC.match(line)
        if m and section and section.startswith(".bank"):
            bank_funcs.setdefault(section, set()).add(int(m.group(1), 16))

    problems = []
    section = func = None
    for line in out.splitlines():
        m = SECTION.match(line)
        if m:
            section = m.group(1)
            continue
        m = FUNC.match(line)
        if m:
            func = m.group(2)
            continue
        # bank 5 starts with the turtle images (data, before its first
        # function: x16/motion.s); bytes there that disassemble as code
        # aren't code
        if section == ".bank5" and func in (None, ".bank5"):
            continue
        if section and section.startswith(".bank") and BANKWRITE.match(line):
            problems.append(f"{section} {func}: writes RAM_BANK ($00): {line.strip()}")
            continue
        m = CALL.match(line)
        if not m or section is None:
            continue
        target = int(m.group(3), 16)
        if not 0xA000 <= target < 0xC000:
            continue
        if section.startswith(".bank"):
            # jumps inside a function (jmp to local labels) are fine as long
            # as the target lies in this bank's code range
            if target not in bank_funcs.get(section, set()) and m.group(2) == "jsr":
                problems.append(f"{section} {func}: jsr ${target:04x} (not in {section})")
            elif target >= bank_end.get(section, 0xA000):
                problems.append(f"{section} {func}: {m.group(2)} ${target:04x} (past the end of {section})")
        elif func not in ALLOWED:
            problems.append(f"{section} {func}: {m.group(2)} ${target:04x} (resident code calling a bank)")

    # end of resident RAM use: highest section end below the bank window
    end = 0
    for line in hdr.splitlines():
        m = HDR.match(line)
        if m and not m.group(1).startswith(".zp"):
            size, vma = int(m.group(2), 16), int(m.group(3), 16)
            if 0x0800 <= vma < 0xA000:
                end = max(end, vma + size)
    room = STACK_TOP - end
    print(f"C stack: {room} bytes (resident RAM ends at ${end:04x})")
    if room < STACK_MIN:
        problems.append(f"C stack room {room} < {STACK_MIN} bytes")

    for p in problems:
        print(p)
    if problems:
        sys.exit(1)
    print("bank check: ok")


if __name__ == "__main__":
    main()
