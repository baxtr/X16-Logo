# Third-party material

Everything in this repository is our own work except what is listed
here (project rule: check the licence before using outside code or
data, and record it in this file).

| What | Where | From | Licence |
|---|---|---|---|
| VERA's default palette (256 12-bit colours), for the host build's dithering and `LOGO_SCREEN` pictures | `src/hal/host/hal_host.c` `hal_host_pal` | the X16 emulator, [X16Community/x16-emulator](https://github.com/X16Community/x16-emulator) `src/video.c` `default_palette` | 2-clause BSD, Copyright (c) 2019 Michael Steil, (c) 2020 Frank van den Hoef (checked 2026-12-16); the X16 build reads VERA's own palette |
| The `.CRT` cartridge file format (header layout and bank types), followed in `tools/make_cart.py`; no code copied | `tools/make_cart.py` | the X16 emulator, [X16Community/x16-emulator](https://github.com/X16Community/x16-emulator) `src/cartridge.h`, `src/cartridge.c` (r49) | 2-clause BSD, Copyright (c) 2023 Stephen Horn (checked 2026-12-16) |
| How the KERNAL boots a cartridge ("CX16" at $C000 in bank 32, entry at $C004, interrupts off), followed in our own boot code; no code copied | `src/hal/x16/cart/boot.s` | Commander X16 ROM, [X16Community/x16-rom](https://github.com/X16Community/x16-rom) `kernal/drivers/x16/x16.s` `boot_cartridge` (r49; an X16 addition to the KERNAL, not Commodore's code); the Programmer's Reference Guide, "Booting from Cartridges" | 2-clause BSD, per the ROM's `LICENSE.md` (checked 2026-12-16) |
| LABEL's 8x8 font: the X16's ISO-8859-15 character set ("ISO charset (PXLfont)") | `src/prims/font_iso.inc`, made by `tools/make_label_font.py` from the emulator's `rom.bin` | Commander X16 ROM, [X16Community/x16-rom](https://github.com/X16Community/x16-rom) `charset/` | Public domain, per the ROM's `LICENSE.md` (checked 2026-12-11) |

Programs from books (Harvey's *Computer Science Logo Style*, Hutton's
*Programming in Haskell*) were run from their own files to compare
behaviour and are not copied here; `examples/` holds our own versions
written from the descriptions.
