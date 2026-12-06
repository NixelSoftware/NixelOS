#!/usr/bin/env python3

import argparse
import pathlib
import sys

MAGIC1 = b"NXPKG1\n"
MAGIC2 = b"NXPKG2\n"
INDEX_MAGIC = "NXIDX1"
COMMON_FIELDS = ("name", "version", "arch", "summary", "size", "fnv1a32")
MAX_HEADER = 4096
MAX_FILES = 16
MAX_FILE_BYTES = 8 * 1024 * 1024
MAX_PACKAGE_BYTES = 16 * 1024 * 1024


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


def validate_target(target: str) -> str:
    if not target.startswith("/"):
        raise SystemExit("error: target must be an absolute path")
    if len(target) < 6 or len(target) >= 128:
        raise SystemExit("error: target path length is invalid")
    if target.endswith("/"):
        raise SystemExit("error: target must name a file, not a directory")
    if any(ch in target for ch in "\n\r|"):
        raise SystemExit("error: target paths may not contain newlines or '|'")
    if ".." in target:
        raise SystemExit("error: target paths may not contain '..'")
    return target


def build_package(*, name: str, version: str, arch: str, files=None,
                  binary=None, target=None, summary: str,
                  mode: int = 0o755) -> bytes:
    name = validate_name(name)
    version = validate_version(version)
    arch = validate_arch(arch)
    if "\n" in summary or "\r" in summary or "|" in summary:
        raise SystemExit("error: summary must be a single line without '|'")
    if len(summary) > 95:
        raise SystemExit("error: summary is too long (limit 95)")

    if files is None:
        if binary is None or target is None:
            raise SystemExit("error: provide files or binary/target")
        files = [(binary, target, mode)]
    if not files:
        raise SystemExit("error: a package needs at least one file")
    if len(files) > MAX_FILES:
        raise SystemExit(f"error: packages may contain at most {MAX_FILES} files")

    entries = []
    payload = bytearray()
    for source, file_target, file_mode in files:
        source = pathlib.Path(source)
        if not source.is_file():
            raise SystemExit(f"error: {source} does not exist")
        file_target = validate_target(file_target)
        data = source.read_bytes()
        if not data:
            raise SystemExit(f"error: {source} is empty")
        if len(data) > MAX_FILE_BYTES:
            raise SystemExit(
                f"error: {source} is larger than the {MAX_FILE_BYTES}-byte file limit")
        offset = len(payload)
        payload.extend(data)
        entries.append((file_target, int(file_mode), len(data), fnv1a32(data), offset))

    total = len(payload)
    if total > MAX_PACKAGE_BYTES:
        raise SystemExit(
            f"error: package payload is larger than {MAX_PACKAGE_BYTES} bytes")
    total_hash = fnv1a32(bytes(payload))

    if len(entries) == 1:
        file_target, file_mode, size, hashed, offset = entries[0]
        header = (
            MAGIC1.decode() +
            f"name={name}\n"
            f"version={version}\n"
            f"arch={arch}\n"
            f"summary={summary}\n"
            f"target={file_target}\n"
            f"mode=0{file_mode:o}\n"
            f"size={size}\n"
            f"fnv1a32=0x{hashed:08x}\n"
            "\n"
        ).encode()
    else:
        lines = [
            MAGIC2.decode().rstrip("\n"),
            f"name={name}",
            f"version={version}",
            f"arch={arch}",
            f"summary={summary}",
            f"files={len(entries)}",
        ]
        for file_target, file_mode, size, hashed, offset in entries:
            lines.append(
                f"file={file_target}|0{file_mode:o}|{size}|0x{hashed:08x}|{offset}")
        lines.append(f"size={total}")
        lines.append(f"fnv1a32=0x{total_hash:08x}")
        header = ("\n".join(lines) + "\n\n").encode()

    if len(header) > MAX_HEADER:
        raise SystemExit("error: metadata header is too large")
    return header + bytes(payload)


def parse_package(data: bytes) -> dict:
    if data.startswith(MAGIC1):
        version = 1
    elif data.startswith(MAGIC2):
        version = 2
    else:
        raise SystemExit("error: not a .nxp package")
    header, separator, payload = data.partition(b"\n\n")
    if not separator:
        raise SystemExit("error: package has no header terminator")
    if len(header) + 2 > MAX_HEADER:
        raise SystemExit("error: package metadata header is too large")
    if len(payload) > MAX_PACKAGE_BYTES:
        raise SystemExit("error: package payload is too large")

    values = {}
    file_lines = []
    for line in header.decode("utf-8", "replace").splitlines():
        if "=" not in line:
            continue
        key, value = line.split("=", 1)
        key = key.strip()
        value = value.strip()
        if key == "file":
            file_lines.append(value)
        else:
            values.setdefault(key, value)

    missing = [field for field in COMMON_FIELDS if field not in values]
    if missing:
        raise SystemExit(f"error: package is missing {', '.join(missing)}")
    values["size"] = int(values["size"])
    if values["size"] != len(payload):
        raise SystemExit("error: package payload size does not match its header")
    if int(values["fnv1a32"], 16) != fnv1a32(payload):
        raise SystemExit("error: package payload checksum does not match")

    files = []
    if version == 1:
        for field in ("target", "mode"):
            if field not in values:
                raise SystemExit(f"error: package is missing {field}")
        file_target = validate_target(values["target"])
        file_mode = int(values["mode"], 8)
        files.append({
            "target": file_target,
            "mode": file_mode,
            "size": values["size"],
            "hash": values["fnv1a32"],
            "offset": 0,
        })
    else:
        if "files" not in values:
            raise SystemExit("error: package is missing files")
        count = int(values["files"])
        if count != len(file_lines) or count < 1 or count > MAX_FILES:
            raise SystemExit("error: package file count does not match")
        position = 0
        for line in file_lines:
            parts = line.split("|")
            if len(parts) != 5:
                raise SystemExit("error: malformed package file entry")
            file_target, mode_text, size_text, hash_text, offset_text = parts
            file_target = validate_target(file_target)
            file_mode = int(mode_text, 8)
            file_size = int(size_text)
            file_hash = int(hash_text, 16)
            file_offset = int(offset_text)
            if file_offset != position:
                raise SystemExit("error: package file offsets are not contiguous")
            if file_size <= 0 or file_offset + file_size > len(payload):
                raise SystemExit("error: package file extends past its payload")
            if fnv1a32(payload[file_offset:file_offset + file_size]) != file_hash:
                raise SystemExit("error: package file checksum does not match")
            files.append({
                "target": file_target,
                "mode": file_mode,
                "size": file_size,
                "hash": f"0x{file_hash:08x}",
                "offset": file_offset,
            })
            position += file_size
        if position != len(payload):
            raise SystemExit("error: package file sizes do not match its payload")

    values["files"] = files
    values["magic"] = version
    return values


def cmd_build(args: argparse.Namespace) -> int:
    files = None
    if args.file:
        files = [(pathlib.Path(source), target, int(mode, 8))
                 for source, target, mode in args.file]
    elif not args.binary or not args.target:
        raise SystemExit("error: provide --file or --binary/--target")
    data = build_package(
        name=args.name,
        version=args.version,
        arch=args.arch,
        files=files,
        binary=args.binary,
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
    build.add_argument("--binary")
    build.add_argument("--target")
    build.add_argument("--mode", default="755")
    build.add_argument("--file", action="append", nargs=3,
                       metavar=("SOURCE", "TARGET", "MODE"),
                       help="add one file; repeat for a multi-file package")
    build.add_argument("--summary", required=True)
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
