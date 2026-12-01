#!/usr/bin/env python3
"""Wrap a raw ARM payload in a legacy U-Boot uImage (no mkimage needed)."""
import argparse
import struct
import time
import zlib

MAGIC = 0x27051956
OS_LINUX = 5
ARCH_ARM = 2
TYPE_KERNEL = 2
COMP_NONE = 0

HEADER = struct.Struct(">IIIIIIIBBBB32s")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input")
    parser.add_argument("output")
    parser.add_argument("--load", default="0x50008000")
    parser.add_argument("--entry", default=None)
    parser.add_argument("--name", default="NixelOS")
    parser.add_argument("--os", type=int, default=OS_LINUX)
    parser.add_argument("--arch", type=int, default=ARCH_ARM)
    parser.add_argument("--type", type=int, default=TYPE_KERNEL)
    parser.add_argument("--comp", type=int, default=COMP_NONE)
    parser.add_argument("--time", type=int, default=None,
                        help="timestamp (default: now)")
    args = parser.parse_args()

    data = open(args.input, "rb").read()
    load = int(args.load, 0)
    entry = int(args.entry, 0) if args.entry else load
    stamp = args.time if args.time is not None else int(time.time())
    name = args.name.encode()[:31].ljust(32, b"\0")
    dcrc = zlib.crc32(data) & 0xFFFFFFFF

    def pack(hcrc):
        return HEADER.pack(
            MAGIC, hcrc, stamp, len(data), load, entry, dcrc,
            args.os, args.arch, args.type, args.comp, name)

    hcrc = zlib.crc32(pack(0)) & 0xFFFFFFFF
    header = pack(hcrc)

    with open(args.output, "wb") as out:
        out.write(header)
        out.write(data)

    print(f"wrote {args.output}: {len(data)} bytes -> load {load:#x} entry {entry:#x}")
    print(f"  header crc {hcrc:#010x}  data crc {dcrc:#010x}")


if __name__ == "__main__":
    main()
