#!/usr/bin/env python3
"""make_cart.py NM LOGO.elf BOOT.BIN LOGO.PRG LOGO.BNK OUT.BIN OUT.CRT [library files...]

Builds the X16 Logo cartridge (Step 8e): a ROM image starting at
cartridge bank 32, as two files with the same contents:

  OUT.BIN  raw, 16 KB per bank from bank 32: for x16emu -cartbin and for
           programming a physical cartridge's ROM or flash
  OUT.CRT  x16emu's cartridge file (-cart): a 480-byte header, then the
           banks; the banks are marked ROM, so a stray write is ignored
           as on the real thing

Layout (src/hal/x16/cart/boot.s has the boot code and the header):
  bank 32      BOOT.BIN: "CX16", the boot code, the header, the vectors
  bank 33 on   a stream of 256-byte pages, in order:
               LOGO.PRG without its 2-byte load address ($0801)
               LOGO.BNK (RAM banks 1-17, 8 KB each)
               the library: a directory, then the files' bytes

The stream goes on from $FFFF to $C000 in the next bank. Each piece
starts on a page, so boot.s copies whole pages.

The cartridge's copy of LOGO.PRG differs in one byte: hal_code_source
(src/hal/x16/system.c; its address from LOGO.elf, through llvm-nm NM)
is 'C' instead of 'D', so the program knows boot.s has loaded its code
banks and doesn't look for LOGO.BNK on the SD card.

Library directory entries (read by src/hal/x16/file.c):
  name, NUL-ended ("LOGOLIB/MAP.LG", as the program asks for it)
  address (2, little-endian), bank (1), size (2)
and an empty name (a single 0) at the end. The header's place for the
directory is also address, bank (file.c's struct cart_pos).

The .CRT format is x16emu's (src/cartridge.h, cartridge.c: BSD
licence; only the format is followed here, see docs/THIRD_PARTY.md).
"""
import os
import subprocess
import sys

BANK = 0x4000          # a cartridge ROM bank: $C000-$FFFF
FIRST = 32             # the first cartridge bank
COPIER = 0x9E00        # boot.s's copier in low RAM: LOGO.PRG must end below
HDR = {"id": 0x07, "prg": 0x0C, "pin": 0x11, "lib": 0x16, "entry": 0x19}
CART_BANKS = 224       # banks 32-255


class Stream:
    """The pages after the boot bank, with each piece's cartridge place."""

    def __init__(self):
        self.data = bytearray()

    def place(self):
        """(bank, address) of the next byte."""
        off = len(self.data)
        return FIRST + 1 + off // BANK, 0xC000 + off % BANK

    def align_bank(self):
        rem = len(self.data) % BANK
        if rem:
            self.data += bytes(BANK - rem)

    def add(self, b, align=True):
        at = self.place()
        self.data += b
        if align and len(self.data) % 256:
            self.data += bytes(256 - len(self.data) % 256)
        return at


def entry_of(prg):
    """The address after BASIC's SYS in the PRG's stub (llvm-mos puts
    `10 SYS nnnn` first): where boot.s starts the program."""
    stub = prg[2:40]
    sys_at = stub.index(0x9E)   # the SYS token
    digits = bytearray()
    for c in stub[sys_at + 1:]:
        if c == 0x20:
            continue
        if not 0x30 <= c <= 0x39:
            break
        digits.append(c)
    return int(digits.decode())


def symbol(nm, elf, name):
    """The address of `name` in the ELF."""
    for line in subprocess.run([nm, elf], capture_output=True, text=True, check=True).stdout.splitlines():
        f = line.split()
        if len(f) == 3 and f[2] == name:
            return int(f[0], 16)
    sys.exit(f"{elf}: no symbol {name}")


def put(b, at, n, value):
    b[at:at + n] = value.to_bytes(n, "little")


def main():
    nm, elf, boot_path, prg_path, pin_path, bnk_path, out_bin, out_crt = sys.argv[1:9]
    libs = sys.argv[9:]
    boot = bytearray(open(boot_path, "rb").read())
    prg = bytearray(open(prg_path, "rb").read())
    pin = open(pin_path, "rb").read()
    bnk = open(bnk_path, "rb").read()
    if len(boot) != BANK or boot[0:4] != b"CX16" or boot[HDR["id"]:HDR["id"] + 4] != b"LOGO":
        sys.exit(f"{boot_path}: not the boot bank boot.s makes")
    if prg[0:2] != b"\x01\x08":
        sys.exit(f"{prg_path}: doesn't load at $0801")
    src = symbol(nm, elf, "hal_code_source") - 0x0801 + 2
    if not 2 <= src < len(prg) or prg[src] != ord("D"):
        sys.exit(f"{prg_path}: hal_code_source isn't 'D' where {elf} says it is")
    prg[src] = ord("C")
    body = bytes(prg[2:])
    if 0x0801 + -(-len(body) // 256) * 256 > COPIER:
        sys.exit(f"{prg_path}: {len(body)} bytes would overwrite the copier at ${COPIER:04X}")
    if len(pin) != 0x2000:
        sys.exit(f"{pin_path}: must be 8 KB")
    if len(bnk) % 0x2000:
        sys.exit(f"{bnk_path}: not whole 8 KB banks")

    s = Stream()
    prg_at = s.add(body)
    pin_at = s.add(pin)
    s.align_bank()
    bnk_at = s.add(bnk)
    assert bnk_at[1] == 0xC000
    s.align_bank()   # keep the last LOGO.BNK ROM bank's $FFFA-$FFFB free for the NMI vector
    bnk_end_bank = s.place()[0]

    # the library: the directory, then the files (each file's place is
    # known only once the directory's size is, so size it first)
    names = []
    for path in libs:
        name = "LOGOLIB/" + os.path.basename(path).upper()
        names.append((name, open(path, "rb").read()))
    dir_len = sum(len(n) + 1 + 5 for n, _ in names) + 1
    lib_at = s.place()
    off = len(s.data) + dir_len
    directory = bytearray()
    for name, text in names:
        bank, addr = FIRST + 1 + off // BANK, 0xC000 + off % BANK
        directory += name.encode("ascii") + b"\0"
        directory += addr.to_bytes(2, "little") + bytes([bank]) + len(text).to_bytes(2, "little")
        off += len(text)
    directory += b"\0"
    assert len(directory) == dir_len
    s.add(directory, align=False)
    for _, text in names:
        s.add(text, align=False)

    put(boot, HDR["prg"], 1, prg_at[0])
    put(boot, HDR["prg"] + 1, 2, prg_at[1])
    put(boot, HDR["prg"] + 3, 2, -(-len(body) // 256))
    put(boot, HDR["pin"], 1, pin_at[0])
    put(boot, HDR["pin"] + 1, 2, pin_at[1])
    put(boot, HDR["pin"] + 3, 1, bnk_at[0])
    put(boot, HDR["pin"] + 4, 1, len(pin) // 256)
    put(boot, HDR["lib"], 2, lib_at[1])
    put(boot, HDR["lib"] + 2, 1, lib_at[0])
    put(boot, HDR["entry"], 2, entry_of(prg))

    rom = boot + s.data
    if len(rom) % BANK:
        rom += bytes(BANK - len(rom) % BANK)
    banks = len(rom) // BANK
    if banks > CART_BANKS:
        sys.exit(f"{banks} banks: a cartridge has at most {CART_BANKS}")

    # Patch $FFFA-$FFFB (6502 NMI vector) of every LOGO.BNK ROM bank to
    # point to resident cart_nmi_rti so pressing the physical NMI button
    # during cart_copy_bank cannot crash the X16.
    nmi_rti = symbol(nm, elf, "cart_nmi_rti")
    for b in range(bnk_at[0], bnk_end_bank):
        vec = (b - FIRST) * BANK + 0x3FFA
        assert rom[vec:vec + 2] == b"\x00\x00", f"cartridge ROM bank {b} $FFFA-$FFFB not free"
        put(rom, vec, 2, nmi_rti)
    # Also patch trailing library ROM bank(s) when $FFFA-$FFFB is unused padding
    for b in range(bnk_end_bank, FIRST + banks):
        vec = (b - FIRST) * BANK + 0x3FFA
        if rom[vec:vec + 2] == b"\x00\x00":
            put(rom, vec, 2, nmi_rti)
    with open(out_bin, "wb") as f:
        f.write(rom)

    # x16emu's .CRT: magic, version, four 32-byte text fields, 96 bytes
    # reserved, one byte per bank 32-255 (1 = ROM), then the ROM banks
    def text(t, n):
        return t.encode("ascii")[:n].ljust(n, b"\0")
    hdr = b"CX16 CARTRIDGE\r\n" + b"01.00".ljust(16, b" ")
    hdr += text("X16 Logo", 32) + text("Tim Patton", 32)
    hdr += text("See LICENSE", 32) + text(os.environ.get("CART_VERSION", ""), 32)
    hdr += bytes(96) + bytes([1] * banks + [0] * (CART_BANKS - banks))
    assert len(hdr) == 480
    with open(out_crt, "wb") as f:
        f.write(hdr + rom)

    print(f"  cartridge: banks {FIRST}-{FIRST + banks - 1} ({banks * 16} KB); "
          f"LOGO.PRG {len(body)}, LOGO.BNK {len(bnk)}, library {len(names)} files "
          f"{sum(len(t) for _, t in names)} bytes")


if __name__ == "__main__":
    main()
