#!/usr/bin/env python3

import argparse
import pathlib
import shutil
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import nixpkg

PACKAGES = (
    ("pkg", "1.0.0", "NixelOS package manager", {
        "x86": ("pkg.bin", "/usr/bin/pkg.bin"),
        "arm": ("pkg_arm.bin", "/usr/bin/pkg_arm.bin"),
    }),
    ("fastfetch", "1.1.0", "System information tool", {
        "x86": ("fastfetch.bin", "/usr/bin/fastfetch.bin"),
    }),
    ("curl", "0.1.0", "HTTP client for the command line", {
        "x86": ("curl.bin", "/usr/bin/curl.bin"),
        "arm": ("curl_arm.bin", "/usr/bin/curl_arm.bin"),
    }),
    ("http_test", "1.0.0", "Minimal HTTP request tester", {
        "x86": ("http_test.bin", "/usr/bin/http_test.bin"),
        "arm": ("http_test_arm.bin", "/usr/bin/http_test_arm.bin"),
    }),
    ("netdiag", "1.0.0", "Network diagnostics tool", {
        "x86": ("netdiag.bin", "/usr/bin/netdiag.bin"),
        "arm": ("netdiag_arm.bin", "/usr/bin/netdiag_arm.bin"),
    }),
    ("ping", "1.0.0", "ICMP echo client", {
        "x86": ("ping.bin", "/usr/bin/ping.bin"),
        "arm": ("ping_arm.bin", "/usr/bin/ping_arm.bin"),
    }),
    ("lspci", "1.0.0", "List PCI devices", {
        "x86": ("lspci.bin", "/usr/bin/lspci.bin"),
        "arm": ("lspci_arm.bin", "/usr/bin/lspci_arm.bin"),
    }),
    ("sysdiag", "1.0.0", "System diagnostics", {
        "x86": ("sysdiag.bin", "/usr/sbin/sysdiag.bin"),
        "arm": ("sysdiag_arm.bin", "/usr/bin/sysdiag_arm.bin"),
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
