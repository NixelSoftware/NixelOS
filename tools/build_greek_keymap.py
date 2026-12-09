#!/usr/bin/env python3
"""Build resources/keymaps/el.kmap (standard Greek layout) from en-us.kmap.

QEMU ships no Greek keymap, so the layout is derived from the US one: each
Latin letter key is replaced by the Greek letter on the same key. AltGr types
the Latin letter (AltGr+Shift for capitals) so passwords and commands stay
reachable. The key right of L is the dead tonos / dialytika key.
"""
import pathlib
import struct
import sys

ACUTE, DIAERESIS = 1, 5
GREEK = {
    'w': 'ςΣ', 'e': 'εΕ', 'r': 'ρΡ', 't': 'τΤ', 'y': 'υΥ', 'u': 'θΘ', 'i': 'ιΙ',
    'o': 'οΟ', 'p': 'πΠ', 'a': 'αΑ', 's': 'σΣ', 'd': 'δΔ', 'f': 'φΦ', 'g': 'γΓ',
    'h': 'ηΗ', 'j': 'ξΞ', 'k': 'κΚ', 'l': 'λΛ', 'z': 'ζΖ', 'x': 'χΧ', 'c': 'ψΨ',
    'v': 'ωΩ', 'b': 'βΒ', 'n': 'νΝ', 'm': 'μΜ',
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
        if ch in GREEK:
            lower, upper = GREEK[ch]
            altgr[sc] = ord(ch)
            base[sc], shift[sc] = ord(lower), ord(upper)
        elif ch == 'q':
            altgr[sc] = ord('q')
            base[sc], shift[sc] = ord(';'), ord(':')
        elif ch == ';':
            altgr[sc] = ord(';')
            base[sc], shift[sc] = 0x110000 | ACUTE, 0x110000 | DIAERESIS
    data = bytearray(b"NXKM") + bytes([1, 0, 0, 0])
    for t in (base, shift, altgr):
        for v in t:
            data += struct.pack("<I", v)
    out.write_bytes(data)
    print(f"wrote {out} ({len(data)} bytes)")

if __name__ == "__main__":
    main()
