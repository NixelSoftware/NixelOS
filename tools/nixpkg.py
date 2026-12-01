#!/usr/bin/env python3

import argparse
import pathlib
import sys

MAGIC = b"NXPKG1\n"
INDEX_MAGIC = "NXIDX1"
FIELDS = ("name", "version", "arch", "summary", "target", "mode",
          "size", "fnv1a32")


def fnv1a32(data: bytes) -> int:
    value = 2166136261
    for byte in data:
        value ^= byte
        value = (value * 16777619) & 0xFFFFFFFF
    return value


def validate_name(name: str) -> str:
    if not name or len(name) > 32:
        raise SystemExit("error: package names are 1-32 characters")
    allowed = set("abcdefghijklmnopqrstuvwxyz0123456789-_+.")
    if any(ch not in allowed for ch in name):
        raise SystemExit("error: package names may contain a-z, 0-9, - _ + .")
    return name


def validate_version(version: str) -> str:
    if not version or len(version) > 19:
        raise SystemExit("error: versions are 1-19 characters")
    allowed = set("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-+")
    if any(ch not in allowed for ch in version):
        raise SystemExit("error: versions may contain letters, digits, . - +")
    return version


def validate_arch(arch: str) -> str:
    if not arch or len(arch) > 11:
        raise SystemExit("error: arch is 1-11 characters")
    return arch


def build_package(*, name: str, version: str, arch: str, binary: pathlib.Path,
                  target: str, summary: str, mode: int = 0o755) -> bytes:
    name = validate_name(name)
    version = validate_version(version)
    arch = validate_arch(arch)
    if not target.startswith("/"):
        raise SystemExit("error: target must be an absolute path")
    if len(target) >= 128:
        raise SystemExit("error: target path is too long (limit 127)")
    if "\n" in summary or "\r" in summary:
        raise SystemExit("error: summary must be a single line")
    if len(summary) > 95:
        raise SystemExit("error: summary is too long (limit 95)")
    payload = binary.read_bytes()
    if not payload:
        raise SystemExit(f"error: {binary} is empty")
    header = (
        MAGIC.decode() +
        f"name={name}\n"
        f"version={version}\n"
        f"arch={arch}\n"
        f"summary={summary}\n"
        f"target={target}\n"
        f"mode=0{mode:o}\n"
        f"size={len(payload)}\n"
        f"fnv1a32=0x{fnv1a32(payload):08x}\n"
        "\n"
    ).encode()
    if len(header) > 2048:
        raise SystemExit("error: metadata header is too large")
    return header + payload


def parse_package(data: bytes) -> dict:
    if not data.startswith(MAGIC):
        raise SystemExit("error: not a .nxp package")
    header, separator, payload = data.partition(b"\n\n")
    if not separator:
        raise SystemExit("error: package has no header terminator")
    values = {}
    for line in header[len(MAGIC):].decode("utf-8", "replace").splitlines():
        if "=" not in line:
            continue
        key, value = line.split("=", 1)
        values[key.strip()] = value.strip()
    missing = [field for field in FIELDS if field not in values]
    if missing:
        raise SystemExit(f"error: package is missing {', '.join(missing)}")
    values["size"] = int(values["size"])
    if values["size"] != len(payload):
        raise SystemExit("error: package payload size does not match its header")
    if int(values["fnv1a32"], 16) != fnv1a32(payload):
        raise SystemExit("error: package payload checksum does not match")
    return values


def cmd_build(args: argparse.Namespace) -> int:
    binary = pathlib.Path(args.binary)
    if not binary.is_file():
        raise SystemExit(f"error: {binary} does not exist")
    data = build_package(
        name=args.name,
        version=args.version,
        arch=args.arch,
        binary=binary,
        target=args.target,
        summary=args.summary,
        mode=int(args.mode, 8),
    )
    out_dir = pathlib.Path(args.out)
    pool = out_dir / "pool" / args.arch
    pool.mkdir(parents=True, exist_ok=True)
    filename = f"{args.name}-{args.version}-{args.arch}.nxp"
    destination = pool / filename
    destination.write_bytes(data)
    print(f"built {destination} ({len(data)} bytes)")
    if args.index:
        cmd_index(argparse.Namespace(dir=args.out))
    return 0


def cmd_index(args: argparse.Namespace) -> int:
    out_dir = pathlib.Path(args.dir)
    pool = out_dir / "pool"
    if not pool.is_dir():
        raise SystemExit(f"error: {pool} does not exist; build packages first")
    entries = []
    for package in sorted(pool.rglob("*.nxp")):
        data = package.read_bytes()
        values = parse_package(data)
        entries.append((values, package.relative_to(out_dir).as_posix()))
    entries.sort(key=lambda item: (item[0]["name"], item[0]["arch"]))
    lines = [INDEX_MAGIC]
    seen = set()
    for values, path in entries:
        key = (values["name"], values["arch"])
        if key in seen:
            raise SystemExit(
                f"error: duplicate package {values['name']} for {values['arch']}")
        seen.add(key)
        lines.append(
            "|".join((
                values["name"], values["version"], values["arch"],
                str(values["size"]), values["fnv1a32"],
                values["summary"], path,
            ))
        )
    index_path = pathlib.Path(args.dir) / "index.db"
    index_path.write_text("\n".join(lines) + "\n")
    print(f"wrote {index_path} ({len(entries)} packages)")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="NixelOS package builder")
    sub = parser.add_subparsers(dest="command", required=True)

    build = sub.add_parser("build", help="build a .nxp package")
    build.add_argument("--name", required=True)
    build.add_argument("--version", required=True)
    build.add_argument("--arch", default="x86")
    build.add_argument("--binary", required=True)
    build.add_argument("--target", required=True)
    build.add_argument("--summary", required=True)
    build.add_argument("--mode", default="755")
    build.add_argument("--out", default="dist")
    build.add_argument("--index", action="store_true")
    build.set_defaults(func=cmd_build)

    index = sub.add_parser("index", help="regenerate index.db from dist/pool")
    index.add_argument("--dir", default="dist")
    index.set_defaults(func=cmd_index)

    args = parser.parse_args()
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main())
