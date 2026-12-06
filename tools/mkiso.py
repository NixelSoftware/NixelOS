#!/usr/bin/env python3
import argparse
import mmap
import shutil
import struct
import sys
from pathlib import Path

from disk_layout import STAGE2_SECTORS

BLOCK = 2048
PVD_BLOCK = 16
BOOT_RECORD_BLOCK = 17
CATALOG_BLOCK = 18
BOOT_IMAGE_BLOCK = 19
STAGE2_OFFSET = 512
MIN_IMAGE_SIZE = 1024 * 1024


def le16(value):
    return struct.pack("<H", value)


def be16(value):
    return struct.pack(">H", value)


def both16(value):
    return le16(value) + be16(value)


def both32(value):
    return struct.pack("<I", value) + struct.pack(">I", value)


def write_at(image, offset, data):
    if offset + len(data) > len(image):
        raise ValueError(f"structure at {offset} exceeds image size")
    image[offset:offset + len(data)] = data


def make_iso(image_path, boot_path, output_path):
    image_path = Path(image_path)
    boot_path = Path(boot_path)
    output_path = Path(output_path)

    for path in (image_path, boot_path):
        if not path.is_file():
            raise ValueError(f"{path} does not exist")
    size = image_path.stat().st_size
    if size < MIN_IMAGE_SIZE or size % BLOCK:
        raise ValueError(f"{image_path} must be at least 1 MiB and a multiple of 2048 bytes")
    boot = boot_path.read_bytes()
    if len(boot) != 512:
        raise ValueError(f"{boot_path} must be exactly 512 bytes")
    boot_sectors = 1 + STAGE2_SECTORS

    shutil.copyfile(image_path, output_path)
    with output_path.open("r+b") as stream:
        with mmap.mmap(stream.fileno(), 0) as image:
            if image[510:512] != b"\x55\xaa" or image[450] != 0x83:
                raise ValueError(f"{image_path} is not a NixelOS boot image")
            partition_lba = struct.unpack_from("<I", image, 454)[0]
            if partition_lba != 2048:
                raise ValueError(f"expected ext4 at LBA 2048, found {partition_lba}")
            if not any(image[STAGE2_OFFSET:STAGE2_OFFSET + STAGE2_SECTORS * 512]):
                raise ValueError(f"{image_path} is missing stage 2 at byte {STAGE2_OFFSET}")

            cd_boot = bytearray(boot)
            cd_boot[446:512] = image[446:512]
            stage2 = bytes(image[STAGE2_OFFSET:STAGE2_OFFSET + STAGE2_SECTORS * 512])
            write_at(image, BOOT_IMAGE_BLOCK * BLOCK, cd_boot + stage2)

            total_blocks = len(image) // BLOCK

            pvd = bytearray(BLOCK)
            pvd[0] = 1
            pvd[1:6] = b"CD001"
            pvd[6] = 1
            pvd[8:40] = b"NIXELOS".ljust(32, b"\x00")
            pvd[40:72] = b"NIXELOS".ljust(32, b"\x00")
            pvd[80:88] = both32(total_blocks)
            pvd[120:124] = both16(1)
            pvd[124:128] = both16(1)
            pvd[128:132] = both16(BLOCK)
            pvd[132:140] = both32(0)
            root = bytearray(34)
            root[0] = 34
            root[2:10] = both32(5)
            root[10:18] = both32(BLOCK)
            root[25] = 0x02
            pvd[156:190] = root
            write_at(image, PVD_BLOCK * BLOCK, pvd)

            record = bytearray(BLOCK)
            record[0] = 0
            record[1:6] = b"CD001"
            record[6] = 1
            record[7:39] = b"EL TORITO SPECIFICATION".ljust(32, b"\x00")
            struct.pack_into("<I", record, 0x47, CATALOG_BLOCK)
            write_at(image, BOOT_RECORD_BLOCK * BLOCK, record)

            catalog = bytearray(BLOCK)
            validation = bytearray(32)
            validation[0] = 1
            validation[1] = 0
            validation[4:28] = b"NIXELOS".ljust(24, b"\x00")
            checksum = 0
            for offset in range(0, 28, 2):
                checksum += struct.unpack_from("<H", validation, offset)[0]
            struct.pack_into("<H", validation, 28, (-checksum) & 0xFFFF)
            validation[30:32] = b"\x55\xaa"
            catalog[0:32] = validation

            entry = bytearray(32)
            entry[0] = 0x88
            entry[1] = 0x00
            entry[2:4] = le16(0)
            entry[4] = 0
            entry[6:8] = le16(boot_sectors)
            entry[8:12] = struct.pack("<I", BOOT_IMAGE_BLOCK)
            catalog[32:64] = entry
            write_at(image, CATALOG_BLOCK * BLOCK, catalog)

    print(f"Wrote bootable CD image to {output_path} "
          f"({output_path.stat().st_size // (1024 * 1024)} MiB, "
          f"{boot_sectors} boot sectors)")


def main():
    parser = argparse.ArgumentParser(
        description="Build a bootable El Torito installer CD image.")
    parser.add_argument("--image", type=Path, default=Path("installer.img"),
                        help="installer disk image (default: installer.img)")
    parser.add_argument("--boot", type=Path, default=Path("src/boot_cd.bin"),
                        help="El Torito boot entry point (default: src/boot_cd.bin)")
    parser.add_argument("--output", type=Path, default=Path("installer.iso"),
                        help="output ISO (default: installer.iso)")
    args = parser.parse_args()
    try:
        make_iso(args.image, args.boot, args.output)
    except (OSError, ValueError) as error:
        sys.exit(f"ISO creation failed: {error}")


if __name__ == "__main__":
    main()
