#!/usr/bin/env python3

import argparse
import secrets
import struct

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
    parser.add_argument("--text")
    parser.add_argument("--file")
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
