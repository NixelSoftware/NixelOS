#!/usr/bin/env python3
import argparse
import pathlib
import re
import struct

DEAD_MARKS = {
    "dead_acute": 1,
    "dead_grave": 2,
    "dead_circumflex": 3,
    "dead_tilde": 4,
    "dead_diaeresis": 5,
    "dead_cedilla": 6,
    "dead_ring": 7,
}

SPECIAL = {
    "Return": 10,
    "KP_Enter": 10,
    "BackSpace": 8,
    "Tab": 9,
    "Escape": 27,
    "space": 32,
    "Delete": 127,
}

def load_keysyms(path):
    names = {}
    pattern = re.compile(r"^#define XK_(\w+)\s+0x([0-9A-Fa-f]+)(?:\s+/\*.*?U\+([0-9A-Fa-f]{4,6}))?")
    for line in pathlib.Path(path).read_text(errors="replace").splitlines():
        match = pattern.match(line)
        if match:
            value = int(match.group(2), 16)
            # Legacy keysyms (Cyrillic, Greek...) carry their code point in a comment.
            if match.group(3) and value < 0x01000000:
                value = 0x01000000 | int(match.group(3), 16)
            names[match.group(1)] = value
    return names

def keysym_value(name, keysyms):
    if name in SPECIAL:
        return SPECIAL[name]
    if name in DEAD_MARKS:
        return 0x110000 | DEAD_MARKS[name]
    value = keysyms.get(name)
    if value is None:
        match = re.fullmatch(r"U([0-9A-Fa-f]{4,6})", name)   # xkb's U+XXXX keysym names
        if match:
            value = 0x01000000 | int(match.group(1), 16)
    if value is None:
        return None
    if 0x01000000 <= value <= 0x0110FFFF:
        return value & 0x1FFFFF
    if 0x20 <= value <= 0xFF:
        return value
    return None

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--qemu-keymap", required=True)
    parser.add_argument("--keysymdef", required=True)
    parser.add_argument("--output", required=True)
    parser.add_argument("--latin-altgr", metavar="KMAP",
                        help="fill AltGr with this (Latin) keymap's base layer wherever it differs")
    args = parser.parse_args()

    keysyms = load_keysyms(args.keysymdef)
    base = [0] * 128
    shift = [0] * 128
    altgr = [0] * 128
    missing = set()
    for line in pathlib.Path(args.qemu_keymap).read_text(errors="replace").splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        fields = line.split()
        if len(fields) < 2:
            continue
        name, code = fields[0], fields[1]
        if not code.startswith("0x"):
            continue
        scancode = int(code, 16)
        if scancode < 0 or scancode > 127:
            continue
        mods = set(fields[2:])
        if mods & {"control", "alt", "meta", "super", "numlock"}:
            continue
        value = keysym_value(name, keysyms)
        if value is None:
            if name not in SPECIAL and not name.startswith("dead_"):
                missing.add(name)
            continue
        if "altgr" in mods:
            if "shift" in mods:
                continue
            altgr[scancode] = value
        elif "shift" in mods:
            shift[scancode] = value
        else:
            base[scancode] = value

    if args.latin_altgr:
        latin = pathlib.Path(args.latin_altgr).read_bytes()
        for sc in range(128):
            value = struct.unpack_from("<I", latin, 8 + sc * 4)[0]
            if value and value != base[sc] and not altgr[sc]:
                altgr[sc] = value

    data = bytearray(b"NXKM")
    data += bytes([1, 0, 0, 0])
    for table in (base, shift, altgr):
        for value in table:
            data += struct.pack("<I", value)
    pathlib.Path(args.output).write_bytes(data)
    print(f"wrote {args.output} ({len(data)} bytes)")
    print("unmapped:", " ".join(sorted(missing)) or "none")

if __name__ == "__main__":
    main()
