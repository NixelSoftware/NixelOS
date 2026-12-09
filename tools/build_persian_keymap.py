#!/usr/bin/env python3
"""Build resources/keymaps/fa.kmap (standard Persian, ISIRI 9147) from en-us.kmap.

QEMU ships no Persian keymap, so the layout is derived from the US one. Digits
stay ASCII. AltGr types the Latin letter (AltGr+Shift for capitals).
"""
import pathlib
import struct
import sys

BASE = {
    'q': 'ض', 'w': 'ص', 'e': 'ث', 'r': 'ق', 't': 'ف', 'y': 'غ', 'u': 'ع', 'i': 'ه',
    'o': 'خ', 'p': 'ح', '[': 'ج', ']': 'چ', '\\': 'پ',
    'a': 'ش', 's': 'س', 'd': 'ی', 'f': 'ب', 'g': 'ل', 'h': 'ا', 'j': 'ت', 'k': 'ن',
    'l': 'م', ';': 'ک', "'": 'گ',
    'z': 'ظ', 'x': 'ط', 'c': 'ز', 'v': 'ر', 'b': 'ذ', 'n': 'د', 'm': 'ئ', ',': 'و',
}
SHIFT = {
    'a': 'ؤ', 's': 'ئ', 'd': 'ي', 'f': 'إ', 'g': 'أ', 'h': 'آ', 'j': 'ة', 'k': '«',
    'l': '»', ';': '؛', 'z': 'ك', 'c': 'ژ', 'm': 'ء', '/': '؟',
}

def main():
    src = pathlib.Path(sys.argv[1]).read_bytes()
    out = pathlib.Path(sys.argv[2])
    def table(n):
        return [struct.unpack_from("<I", src, 8 + (n * 128 + i) * 4)[0] for i in range(128)]
    base, shift, _ = table(0), table(1), table(2)
    altgr = [0] * 128
    for sc in range(128):
        ch = chr(base[sc]) if 32 <= base[sc] < 127 else ''
        if not ch:
            continue
        if ch in BASE or ch in SHIFT:
            if ch.isalpha() or ch in BASE:
                altgr[sc] = ord(ch)
            if ch in BASE:
                base[sc] = ord(BASE[ch])
            if ch in SHIFT:
                shift[sc] = ord(SHIFT[ch])
            elif ch in BASE and ch.isalpha():
                shift[sc] = base[sc]   # no Persian capitals: Shift types the same letter
    data = bytearray(b"NXKM") + bytes([1, 0, 0, 0])
    for t in (base, shift, altgr):
        for v in t:
            data += struct.pack("<I", v)
    out.write_bytes(data)
    print(f"wrote {out} ({len(data)} bytes)")

if __name__ == "__main__":
    main()
