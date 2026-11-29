#!/usr/bin/env python3
"""Build a NixelOS iPhone 3G RAM-disk blob.

Format (little-endian, 64-byte header):

    u32 magic      'NRAM' (0x4D41524E)
    u32 version    1
    u32 type       1 = text, 2 = RGB565
    u32 width      image width (0 for text)
    u32 height     image height (0 for text)
    u32 length     payload bytes
    u32 checksum   sum of payload bytes
    u32 reserved
    char name[32]

The blob is loaded at 0x09200000 with oibc, above the kernel and below
OpenIBoot's 0x0A000000 heap.
"""

import argparse
import os
import secrets
import struct
import sys

MAGIC = 0x4D41524E
VERSION = 1
HEADER = struct.Struct("<IIIIIIII32s")


def default_text(token):
    return (
        f"NixelOS RAM disk\n"
        f"loaded via oibc\ntoken: {token}\n"
    )


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("output")
    parser.add_argument("--text", help="text payload (default: generated token)")
    parser.add_argument("--file", help="read payload from this file instead")
    parser.add_argument("--name", default="hello.txt")
    parser.add_argument("--type", choices=("text", "rgb565"), default="text")
    parser.add_argument("--width", type=int, default=320)
    parser.add_argument("--height", type=int, default=480)
    parser.add_argument("--token", default=None)
    args = parser.parse_args()

    token = args.token or secrets.token_hex(4)

    if args.file:
        with open(args.file, "rb") as handle:
            payload = handle.read()
    elif args.text is not None:
        payload = args.text.encode()
    else:
        payload = default_text(token).encode()

    width = args.width if args.type == "rgb565" else 0
    height = args.height if args.type == "rgb565" else 0
    kind = 2 if args.type == "rgb565" else 1
    name = args.name.encode()[:31].ljust(32, b"\0")
    checksum = sum(payload) & 0xFFFFFFFF

    header = HEADER.pack(
        MAGIC, VERSION, kind, width, height,
        len(payload), checksum, 0, name
    )

    with open(args.output, "wb") as handle:
        handle.write(header)
        handle.write(payload)

    print(f"wrote {args.output}")
    print(f"  name     {args.name}")
    print(f"  type     {args.type}")
    print(f"  length   {len(payload)} bytes")
    print(f"  checksum 0x{checksum:08x}")
    if not args.file and args.text is None:
        print(f"  token    {token}")


if __name__ == "__main__":
    main()
