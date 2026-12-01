#!/usr/bin/env python3

import argparse
import pathlib
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import nixpkg


def test_round_trip(work: pathlib.Path) -> None:
    binary = work / "hello.bin"
    payload = bytes(range(256)) * 13
    binary.write_bytes(payload)
    data = nixpkg.build_package(
        name="hello", version="1.2.3", arch="x86", binary=binary,
        target="/usr/bin/hello.bin", summary="Example package",
    )
    values = nixpkg.parse_package(data)
    assert values["name"] == "hello"
    assert values["version"] == "1.2.3"
    assert values["arch"] == "x86"
    assert values["target"] == "/usr/bin/hello.bin"
    assert values["mode"] == "0755"
    assert values["size"] == len(payload)
    assert values["fnv1a32"] == f"0x{nixpkg.fnv1a32(payload):08x}"


def test_corruption_detected(work: pathlib.Path) -> None:
    binary = work / "bad.bin"
    binary.write_bytes(b"payload")
    data = bytearray(nixpkg.build_package(
        name="bad", version="1.0", arch="x86", binary=binary,
        target="/usr/bin/bad.bin", summary="Corrupt me",
    ))
    data[-1] ^= 0xFF
    try:
        nixpkg.parse_package(bytes(data))
    except SystemExit:
        return
    raise AssertionError("corrupted payload was accepted")


def test_index(work: pathlib.Path) -> None:
    out = work / "dist"
    pool = out / "pool"
    pool.mkdir(parents=True)
    for name, arch in (("zeta", "x86"), ("alpha", "x86"), ("alpha", "arm")):
        binary = work / f"{name}-{arch}.bin"
        binary.write_bytes(f"{name}-{arch}".encode())
        target = f"/usr/bin/{name}.bin" if arch == "x86" else f"/usr/bin/{name}_arm.bin"
        path = pool / arch / f"{name}-1.0-{arch}.nxp"
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(nixpkg.build_package(
            name=name, version="1.0", arch=arch, binary=binary,
            target=target, summary=name.title(),
        ))
    nixpkg.cmd_index(argparse.Namespace(dir=str(out)))
    lines = (out / "index.db").read_text().splitlines()
    assert lines[0] == "NXIDX1"
    assert lines[1].split("|")[0:3] == ["alpha", "1.0", "arm"]
    assert lines[1].endswith("pool/arm/alpha-1.0-arm.nxp")
    assert lines[2].split("|")[0:3] == ["alpha", "1.0", "x86"]
    assert lines[2].endswith("pool/x86/alpha-1.0-x86.nxp")
    assert lines[3].split("|")[0:3] == ["zeta", "1.0", "x86"]


def test_build_layout(work: pathlib.Path) -> None:
    out = work / "myrepo"
    binary = work / "tool.bin"
    binary.write_bytes(b"tool")
    nixpkg.cmd_build(argparse.Namespace(
        name="tool", version="2.0", arch="arm", binary=str(binary),
        target="/usr/bin/tool_arm.bin", summary="Tool", mode="755",
        out=str(out), index=True,
    ))
    package = out / "pool" / "arm" / "tool-2.0-arm.nxp"
    assert package.is_file()
    index = (out / "index.db").read_text()
    assert "pool/arm/tool-2.0-arm.nxp" in index


def main() -> int:
    with tempfile.TemporaryDirectory() as directory:
        work = pathlib.Path(directory)
        test_round_trip(work)
        test_corruption_detected(work)
        test_index(work)
        test_build_layout(work)
    print("nixpkg tests: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
