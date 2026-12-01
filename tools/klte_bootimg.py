#!/usr/bin/env python3
"""Build a klte boot.img: stock image with its kernel slot replaced.
Keeps the stock ramdisk, QCDT and header so Aboot accepts it."""
import struct, sys
from pathlib import Path

if len(sys.argv) != 4:
    sys.exit("usage: klte_bootimg.py <stock-boot.img> <payload.bin> <out.img>")
img = bytearray(Path(sys.argv[1]).read_bytes())
payload = Path(sys.argv[2]).read_bytes()
if img[:8] != b"ANDROID!":
    sys.exit("not an Android boot image")
ksize, kaddr, _, _, _, _, _, page = struct.unpack_from("<8I", img, 8)
if len(payload) > ksize:
    sys.exit(f"payload {len(payload)} > kernel slot {ksize}")
img[page:page + ksize] = payload + b"\0" * (ksize - len(payload))
Path(sys.argv[3]).write_bytes(img)
print(f"kernel slot @0x{page:x}, load 0x{kaddr:x}, payload {len(payload)} B, out {len(img)} B")
