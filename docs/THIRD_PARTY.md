# Third-party material

Everything in this repository is our own work except what is listed
here (project rule: check the licence before using outside code or
data, and record it in this file).

| What | Where | From | Licence |
|---|---|---|---|
| VERA's default palette (256 12-bit colours), for the host build's dithering and `LOGO_SCREEN` pictures | `src/hal/host/hal_host.c` `hal_host_pal` | the X16 emulator, [X16Community/x16-emulator](https://github.com/X16Community/x16-emulator) `src/video.c` `default_palette` | 2-clause BSD, Copyright (c) 2019 Michael Steil, (c) 2020 Frank van den Hoef (checked 2026-12-16); the X16 build reads VERA's own palette |
| LABEL's 8x8 font: the X16's ISO-8859-15 character set ("ISO charset (PXLfont)") | `src/prims/font_iso.inc`, made by `tools/make_label_font.py` from the emulator's `rom.bin` | Commander X16 ROM, [X16Community/x16-rom](https://github.com/X16Community/x16-rom) `charset/` | Public domain, per the ROM's `LICENSE.md` (checked 2026-12-11) |

Programs from books (Harvey's *Computer Science Logo Style*, Hutton's
*Programming in Haskell*) were run from their own files to compare
behaviour and are not copied here; `examples/` holds our own versions
written from the descriptions.
