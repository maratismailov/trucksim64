#!/usr/bin/env python3
"""
Assembles a standard CIC-6102 N64 ROM (.z64) from:
  - 64-byte N64 ROM header (with Advanced Homebrew Header for EEPROM 4K auto-detect)
  - 4032-byte official CIC-6102 IPL3 bootcode (/usr/lib/n64/PR/bootcode/boot.6102)
  - Raw ELF binary loaded at 0x80000400 (must be <= 1 MiB for single CIC-6102 boot DMA)

Run `makemask <output.z64>` afterwards to pad and compute CIC-6102 CRC1/CRC2 checksums.
"""

import struct
import sys


def main():
    if len(sys.argv) != 4:
        print(f"Usage: {sys.argv[0]} <boot.6102> <code.bin> <out.z64>", file=sys.stderr)
        sys.exit(1)

    ipl3_path, bin_path, out_path = sys.argv[1], sys.argv[2], sys.argv[3]

    with open(ipl3_path, "rb") as f:
        ipl3 = f.read()
    if len(ipl3) != 4032:
        raise RuntimeError(f"Expected 4032-byte CIC-6102 IPL3, got {len(ipl3)} bytes")

    with open(bin_path, "rb") as f:
        code = f.read()
    if len(code) > 0x100000:
        raise RuntimeError(
            f"Boot segment too large for CIC-6102 1 MiB DMA: {len(code)} bytes > 1048576 bytes"
        )

    # 64-byte N64 ROM header (big-endian .z64)
    header = bytearray(64)
    struct.pack_into(">I", header, 0x00, 0x80371240)  # PI BSD Dom1 config
    struct.pack_into(">I", header, 0x04, 0x0000000F)  # Clock rate
    struct.pack_into(">I", header, 0x08, 0x80000400)  # Entry point PC
    struct.pack_into(">I", header, 0x0C, 0x00001449)  # libultra 2.0L release
    # 0x10..0x17: CRC1 & CRC2 (filled by makemask)
    # 0x20..0x33: 20-byte ASCII title
    title = b"TRUCKSIM 64".ljust(20, b" ")[:20]
    header[0x20:0x34] = title
    # 0x3B..0x3F: Cartridge ID + Advanced Homebrew ROM Header
    header[0x3B] = ord("N")   # Cartridge media
    header[0x3C] = ord("E")   # 'ED' = Advanced Homebrew ROM Header
    header[0x3D] = ord("D")
    header[0x3E] = ord("E")   # NTSC-U (safe default across Rice/Glide64/Mupen/ParaLLEl/Ares)
    header[0x3F] = 0x10       # High nibble 1 = EEPROM 4Kbit, Low nibble 0 = no RTC

    rom = bytearray()
    rom.extend(header)
    rom.extend(ipl3)
    rom.extend(code)

    # CIC-6102 always DMAs & checksums 1 MiB starting at 0x1000 -> zero-pad to 0x101000,
    # then pad to an exact 2 MiB (0x200000) power-of-two ROM for maximum emulator/flashcart compatibility.
    min_crc_end = 0x101000
    if len(rom) < min_crc_end:
        rom.extend(b"\x00" * (min_crc_end - len(rom)))

    target_size = 0x200000
    if len(rom) < target_size:
        rom.extend(b"\xFF" * (target_size - len(rom)))

    with open(out_path, "wb") as f:
        f.write(rom)

    print(f"Assembled {out_path}: code={len(code)} bytes, pre-makemask ROM={len(rom)} bytes")


if __name__ == "__main__":
    main()
