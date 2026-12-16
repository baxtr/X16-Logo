# src/prims

Logo primitives, grouped by area (arithmetic, data, control, variables,
turtle, sound, files, editor). On the X16 each group runs from a code bank
(`#pragma clang section`, see `src/core/bank.h`) and is called through
`prim_call`. See [docs/PLAN.md](../../docs/PLAN.md).

**Adding a primitive:** one line in `prims.def` (name, function, inputs;
the macro picks the code bank), and the function in its group's file.
The names go to code bank 14 (`names.c`, `names.h`), out of resident
RAM; read one with `prim_name(i)`, never from the table directly.
