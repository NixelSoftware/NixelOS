#!/usr/bin/env python3

import argparse
import pathlib
import shutil
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import nixpkg

PACKAGES = (
    ("pkg", "1.0.1", "NixelOS package manager", {
        "x86": [("pkg.bin", "/usr/bin/pkg.bin", 0o755)],
        "arm": [("pkg_arm.bin", "/usr/bin/pkg_arm.bin", 0o755)],
    }),
    ("fastfetch", "1.1.0", "System information tool", {
        "x86": [("fastfetch.bin", "/usr/bin/fastfetch.bin", 0o755)],
    }),
    ("doom", "1.9", "Doom shareware port", {
        "x86": [("doom.bin", "/usr/bin/doom.bin", 0o755)],
    }),
    ("chess", "1.0.0", "Chess game", {
        "x86": [
            ("chess.bin", "/usr/bin/chess.bin", 0o755),
            ("resources/chess.bmp", "/usr/share/nixel/images/chess.bmp", 0o644),
        ],
    }),
    ("hexview", "1.0.0", "Hex viewer", {
        "x86": [("hexview.bin", "/usr/bin/hexview.bin", 0o755)],
    }),
    ("vncserver", "1.1.0", "VNC server for the NixelOS desktop", {
        "x86": [("vncserver.bin", "/usr/bin/vncserver.bin", 0o755)],
    }),
    ("ftpserver", "1.0.0", "FTP server for NixelOS", {
        "x86": [("ftpserver.bin", "/usr/bin/ftpserver.bin", 0o755)],
    }),
    ("cloudflared", "0.2.1", "Cloudflare Tunnel connector (HTTP/2 transport)", {
        "x86": [("cloudflared.bin", "/usr/bin/cloudflared.bin", 0o755)],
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

    for name, version, summary, arch_files in PACKAGES:
        for arch, files in arch_files.items():
            if args.arch and arch != args.arch:
                continue
            sources = []
            for binary, target, mode in files:
                source = root / binary
                if not source.is_file():
                    raise SystemExit(f"error: {source} is missing; build it first")
                sources.append((source, target, mode))
            data = nixpkg.build_package(
                name=name, version=version, arch=arch, files=sources,
                summary=summary,
            )
            destination = dist / "pool" / arch / f"{name}-{version}-{arch}.nxp"
            destination.parent.mkdir(parents=True, exist_ok=True)
            destination.write_bytes(data)
            print(f"built {destination.relative_to(root)} ({len(data)} bytes)")

    nixpkg.cmd_index(argparse.Namespace(dir=str(dist)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
