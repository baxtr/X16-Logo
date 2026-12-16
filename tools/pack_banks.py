#!/usr/bin/env python3
"""pack_banks.py OUT.BNK BANKS_DIR bankpin.bin bank1.bin [bank2.bin ...]

Pads each raw bank image to 8 KB and writes the 4-byte signature the loader
checks (last 4 bytes: 'L', 'G', bank number, 0x5A). Writes:
  - BANKS_DIR/PIN      8 KB pinned RAM bank 1 (zeroed $A000-$B3FF + IRQ code
                       at $B400-$BFFB + signature with bank#=0)
  - BANKS_DIR/B01..BN  individual 8 KB demand-paged code banks for SD/HostFS
  - OUT.BNK            concatenation of B01..BN for the cartridge image
"""
import os
import sys

BANK = 0x2000
PIN_OFF = 0x1400   # $B400 - $A000
SIG = 4
NMI_RESERVE = 2    # $BFFA-$BFFB reserved for cartridge NMI vector ($FFFA-$FFFB)


def main():
    out, banks_dir, pin_path, images = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4:]
    os.makedirs(banks_dir, exist_ok=True)

    with open(pin_path, "rb") as f:
        pin_raw = f.read()
    max_code = BANK - SIG - NMI_RESERVE
    if len(pin_raw) > max_code or len(pin_raw) < PIN_OFF:
        sys.exit(f"{pin_path}: {len(pin_raw)} bytes (expected {PIN_OFF}..{max_code})")
    pin_img = (pin_raw + bytes(BANK - SIG - len(pin_raw)) +
               bytes([ord("L"), ord("G"), 0, 0x5A]))
    assert len(pin_img) == BANK
    with open(os.path.join(banks_dir, "B00"), "wb") as f:
        f.write(pin_img)
    print(f"  bank 00: {len(pin_raw) - PIN_OFF:5d} / {max_code - PIN_OFF} bytes (RAM bank 1 @ $B400)")

    data = bytearray()
    for i, path in enumerate(images):
        with open(path, "rb") as f:
            code = f.read()
        if len(code) > max_code:
            sys.exit(f"{path}: {len(code)} bytes, bank holds {max_code}")
        bank = 1 + i
        img = code + bytes(BANK - SIG - len(code)) + bytes([ord("L"), ord("G"), bank, 0x5A])
        assert len(img) == BANK
        with open(os.path.join(banks_dir, f"B{bank:02d}"), "wb") as f:
            f.write(img)
        data += img
        print(f"  bank {bank:2d}: {len(code):5d} / {max_code} bytes")
    with open(out, "wb") as f:
        f.write(data)


if __name__ == "__main__":
    main()
