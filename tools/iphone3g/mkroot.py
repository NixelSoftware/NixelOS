#!/usr/bin/env python3

import argparse
import os
import struct
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

from tools.ext4_builder import build_ext4

SECTORS = 16384


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("output", nargs="?", default="build/arm-iphone3g-full/root.img")
    args = parser.parse_args()

    with tempfile.TemporaryDirectory(prefix="nixel-root-") as temporary:
        root = Path(temporary)
        dirs = {
            "bin": (0, 0o040755),
            "boot": (0, 0o040755),
            "dev": (0, 0o040755),
            "etc": (0, 0o040755),
            "home": (0, 0o040755),
            "home/user": (1000, 0o040750),
            "lib": (0, 0o040755),
            "mnt": (0, 0o040755),
            "opt": (0, 0o040755),
            "proc": (0, 0o040555),
            "root": (0, 0o040700),
            "run": (0, 0o040755),
            "sbin": (0, 0o040755),
            "srv": (0, 0o040755),
            "sys": (0, 0o040555),
            "tmp": (0, 0o041777),
            "usr": (0, 0o040755),
            "usr/bin": (0, 0o040755),
            "usr/lib": (0, 0o040755),
            "usr/lib/nixel": (0, 0o040755),
            "usr/share": (0, 0o040755),
            "usr/share/nixel": (0, 0o040755),
            "usr/share/nixel/images": (0, 0o040755),
            "var": (0, 0o040755),
            "var/lib": (0, 0o040755),
            "var/lib/nixel": (1000, 0o040755),
            "var/log": (0, 0o040755),
        }
        for name, (uid, mode) in dirs.items():
            path = root / name
            path.mkdir(parents=True, exist_ok=True)
            path.chmod(mode & 0o7777)
            if uid:
                os.chown(path, uid, uid)

        files = {
            "etc/hostname": (0, 0o100644, b"nixel\n"),
            "etc/os-release": (0, 0o100644, b'NAME=NixelOS\nID=nixel\nPRETTY_NAME="NixelOS"\n'),
            "etc/time.cfg": (0, 0o100777, struct.pack("<Iii128s", 0x31504e54, 1, 0, b"ntp.nixelos.org")),
            "usr/lib/nixel/wm.component": (0, 0o100644, b"nixel-wm-v1\n"),
            "usr/lib/nixel/dm.component": (0, 0o100644, b"nixel-dm-v1\n"),
            "usr/share/nixel/images/chess.bmp": (0, 0o100644, Path("resources/chess.bmp").read_bytes()),
            "var/log/quark.log": (0, 0o100644, b""),
        }
        for name, (uid, mode, data) in files.items():
            path = root / name
            path.write_bytes(data)
            path.chmod(mode & 0o7777)
            if uid:
                os.chown(path, uid, uid)

        metadata = {}
        for path in sorted(root.rglob("*")):
            rel = path.relative_to(root).as_posix()
            if path.is_dir():
                uid, mode = dirs.get(rel, (0, 0o040755))
                metadata[rel] = (uid, mode)
            else:
                uid, mode = files.get(rel, (0, 0o100644))[:2]
                metadata[rel] = (uid, mode)

        output = Path(args.output)
        output.parent.mkdir(parents=True, exist_ok=True)
        build_ext4(root, metadata, output, SECTORS)

    print(f"wrote {args.output} ({SECTORS * 512} bytes)")


if __name__ == "__main__":
    main()
