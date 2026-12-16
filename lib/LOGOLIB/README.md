# LOGOLIB

The Logo library: one file per procedure, `NAME.LG`, loaded the first
time a program uses `NAME` ("I don't know how to NAME" triggers the
load, as in UCBLogo). A file may define helper procedures too, but may
contain only `TO ... END` definitions and comments. Everything loaded is
buried (hidden from listings). On the X16 this folder sits next to
LOGO.PRG; the build copies it there.

Contents: `MAP MAP.SE FILTER FIND REDUCE CROSSMAP CASCADE CASCADE.2
TRANSFER REMOVE REMDUP COMBINE PICK ISEQ RSEQ PUSH POP QUEUE DEQUEUE`,
`ARCSIN ARCCOS` (degrees; not in UCBLogo), `ATARI.SHAPE` (Atari Logo
shapes for PUTSH; not in UCBLogo), `LIBRARY` (lists these
without loading them, from `INDEX.TXT`: each file's name and first comment
line, made by `tools/make_lib_index.py` when the library changes; give
every new file a usage line first), `LOAD` (over the primitive
`.LOAD`), `EDIT ED EDALL EDPS EDNS EDPLS EDN
EDPL` (over `.EDIT`), and helpers `LIB.COLLECT` and
`LIB.WORD`. They follow the UCBLogo
manual's descriptions; `tests/library.lg` checks them against UCBLogo.
Variables inside library procedures have dotted names (`map.out`) so a
template's own variables aren't hidden by them.
