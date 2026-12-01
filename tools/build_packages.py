#!/usr/bin/env python3

import argparse
import pathlib
import shutil
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import nixpkg

PACKAGES = (
    ("pkg", "1.0.1", "NixelOS package manager", {
        "x86": ("pkg.bin", "/usr/bin/pkg.bin"),
        "arm": ("pkg_arm.bin", "/usr/bin/pkg_arm.bin"),
    }),
    ("fastfetch", "1.1.0", "System information tool", {
        "x86": ("fastfetch.bin", "/usr/bin/fastfetch.bin"),
    }),
    ("doom", "1.9", "Doom shareware port", {
        "x86": ("doom.bin", "/usr/bin/doom.bin"),
    }),
    ("chess", "1.0.0", "Chess game", {
        "x86": ("chess.bin", "/usr/bin/chess.bin"),
    }),
    ("hexview", "1.0.0", "Hex viewer", {
        "x86": ("hexview.bin", "/usr/bin/hexview.bin"),
    }),
)


def main() -> int:
    parser = argparse.ArgumentParser(description="NixelOS package repository builder")
    parser.add_argument("--arch", choices=("x86", "arm"))
    args = parser.parse_args()

    root = pathlib.Path(__file__).resolve().parent.parent
    dist = root / "dist"
    if args.arch:
        shutil.rmtree(dist / "pool" / args.arch, ignore_errors=True)
    else:
        shutil.rmtree(dist / "pool", ignore_errors=True)
    (dist / "pool").mkdir(parents=True, exist_ok=True)

    for name, version, summary, binaries in PACKAGES:
        for arch, (binary, target) in binaries.items():
            if args.arch and arch != args.arch:
                continue
            source = root / binary
            if not source.is_file():
                raise SystemExit(f"error: {source} is missing; build it first")
            data = nixpkg.build_package(
                name=name, version=version, arch=arch, binary=source,
                target=target, summary=summary,
            )
            destination = dist / "pool" / arch / f"{name}-{version}-{arch}.nxp"
            destination.parent.mkdir(parents=True, exist_ok=True)
            destination.write_bytes(data)
            print(f"built {destination.relative_to(root)} ({len(data)} bytes)")

    nixpkg.cmd_index(argparse.Namespace(dir=str(dist)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
