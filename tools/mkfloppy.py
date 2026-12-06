#!/usr/bin/env python3
import argparse
import struct
import sys
from pathlib import Path

FLOPPY_SIZE = 1474560
SECTOR = 512
STAGE2_SECTORS = 8


def make_floppy(boot_path, stage2_path, output_path):
    boot = Path(boot_path).read_bytes()
    stage2 = Path(stage2_path).read_bytes()
    if len(boot) != SECTOR:
        raise ValueError(f"{boot_path} must be exactly 512 bytes")
    if not stage2 or len(stage2) > STAGE2_SECTORS * SECTOR:
        raise ValueError(f"{stage2_path} must be between 1 and {STAGE2_SECTORS * SECTOR} bytes")
    reserved = struct.unpack_from("<H", boot, 14)[0]
    if reserved != 1 + STAGE2_SECTORS:
        raise ValueError(
            f"boot sector reserves {reserved} sectors, expected {1 + STAGE2_SECTORS}")
    fat_size = struct.unpack_from("<H", boot, 22)[0]
    root_entries = struct.unpack_from("<H", boot, 17)[0]
    total_sectors = struct.unpack_from("<H", boot, 19)[0]
    root_sectors = (root_entries * 32 + SECTOR - 1) // SECTOR
    data_start = reserved + 2 * fat_size + root_sectors
    if data_start >= total_sectors:
        raise ValueError("BPB layout leaves no data area")
    if total_sectors * SECTOR != FLOPPY_SIZE:
        raise ValueError(
            f"boot sector describes {total_sectors * SECTOR} bytes, expected {FLOPPY_SIZE}")

    image = bytearray(FLOPPY_SIZE)
    image[0:SECTOR] = boot
    image[SECTOR:SECTOR + len(stage2)] = stage2
    for fat in (reserved, reserved + fat_size):
        offset = fat * SECTOR
        image[offset:offset + 3] = b"\xF0\xFF\xFF"

    Path(output_path).write_bytes(image)
    print(f"Wrote 1.44 MiB boot floppy to {output_path} "
          f"(stage 2: {len(stage2)} bytes, data starts at sector {data_start})")


def main():
    parser = argparse.ArgumentParser(
        description="Build the NixelOS 1.44 MiB boot floppy.")
    parser.add_argument("--boot", type=Path, default=Path("src/floppy_boot.bin"),
                        help="floppy boot sector (default: src/floppy_boot.bin)")
    parser.add_argument("--stage2", type=Path, default=Path("src/floppy_stage2.bin"),
                        help="floppy menu loader (default: src/floppy_stage2.bin)")
    parser.add_argument("--output", type=Path, default=Path("nixelos-boot.img"),
                        help="output image (default: nixelos-boot.img)")
    args = parser.parse_args()
    try:
        make_floppy(args.boot, args.stage2, args.output)
    except (OSError, ValueError) as error:
        sys.exit(f"Floppy creation failed: {error}")


if __name__ == "__main__":
    main()
