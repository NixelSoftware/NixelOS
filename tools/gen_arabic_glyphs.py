#!/usr/bin/env python3
"""Generate 8x8 bitmaps for Arabic/Persian presentation forms.

Writes src/kernel/drivers/display/font_arabic.inc, included by font.c.
Joining forms touch the cell edge on row 5 (the baseline) so neighbouring
cells connect: columns 0 (left edge) and 7 (right edge); in right-to-left
text the previous letter sits to the right.

  python3 tools/gen_arabic_glyphs.py            # regenerate the .inc
  python3 tools/gen_arabic_glyphs.py --preview  # ASCII preview of every glyph
"""
import pathlib
import sys

G = {}      # code point -> (name, rows)

def art(*rows):
    rows = [r or "........" for r in rows]
    rows = rows + ["........"] * (8 - len(rows))
    assert len(rows) == 8 and all(len(r) == 8 for r in rows), rows
    return [list(r) for r in rows]

def dots(a, spec):
    """spec: list of (row, col)."""
    for r, c in spec:
        if 0 <= r < 8 and 0 <= c < 8:
            a[r][c] = '#'
    return a

def put(cp, name, a):
    G[cp] = (name, ["".join(r) for r in a])

def above(n, cx):
    if n == 1: return [(2, cx)]
    if n == 2: return [(2, cx - 1), (2, cx + 1)]
    return [(1, cx), (2, cx - 1), (2, cx + 1)]

def below(n, cx):
    if n == 1: return [(7, cx)]
    if n == 2: return [(7, cx - 1), (7, cx + 1)]
    return [(6, cx), (7, cx - 1), (7, cx + 1)]

# ---- skeletons: dict form -> art ; forms: I(solated) F(inal) N(initial) M(edial)
ALEF = {
 'I': art("...##...","...##...","...##...","...##...","...##...","...##...","...##..."),
 'F': art("....##..","....##..","....##..","....##..","....##..","....####","....##.."),
}
BOAT = {
 'I': art("","","","","#.....#.",".#####.."),
 'F': art("","","","","#.......","########"),
 'N': art("","","","....##..","....##..","#######."),
 'M': art("","","","...##...","...##...","########"),
}
DEEP = {   # noon / yeh / alef maksura: deeper bowl in isolated and final
 'I': art("","","","","#.....#.","#.....#.",".#####.."),
 'F': art("","","","","#.......","########",".####..."),
 'N': BOAT['N'], 'M': BOAT['M'],
}
JEEM = {
 'I': art("","","..####..",".#......",".#......","..####..",".....#..","....#..."),
 'F': art("","",".####...","#....#..","#.....##",".#......","#......."),
 'N': art("","","######..","##......","##......","..#....."),
 'M': art("","","..####..",".#....#.","########"),
}
DAL = {
 'I': art("","","....##..","....##..",".#####..","........"),
 'F': art("","","....#...","....##..",".#######"),
}
REH = {
 'I': art("","","","......#.","......#.",".....##.","..###..."),
 'F': art("","","","",".....###","....##..","###....."),
}
SEEN = {
 'I': art("","","","#.#.#.#.","#.#.#.#.","#######.","#.....#.",".#####.."),
 'F': art("","","","..#.#.#.","..#.#.#.","########","#.....#.",".#####.."),
 'N': art("","","","#.#.#.#.","#.#.#.#.","#######."),
 'M': art("","","","#.#.#.#.","#.#.#.#.","########"),
}
SAD = {
 'I': art("","","..####..",".#....#.",".######.","#.....#.",".#####.."),
 'F': art("","","..####..",".#....#.","########","#.....#.",".#####.."),
 'N': art("","",".#####..",".#...#..","#######."),
 'M': art("","","..###...",".#..#...","########"),
}
TAH = {
 'I': art("....#...","....#...","....#...","..###...",".#...#..",".######."),
 'F': art("....#...","....#...","....#...","..###...",".#...#..","########"),
 'N': art("....#...","....#...","....#...",".####...",".#..#...","#######."),
 'M': art("....#...","....#...","....#...",".####...",".#..#...","########"),
}
AIN = {
 'I': art("","..###...",".#..#...","..##....","#...#...",".###...."),
 'F': art("","...##...","..#..#..","...##...","########","#.....#.",".#####.."),
 'N': art("",".###....","#..#....","..##....","#######."),
 'M': art("","..##....",".#..#...","...##...","########"),
}
FEH = {
 'I': art("","..##....",".#..#...","..###...","#...#...",".###...."),
 'F': art("","..##....",".#..#...","..###...","########","#.....#.",".#####.."),
 'N': art("","..##....",".#..#...",".###....","#######."),
 'M': art("","..##....",".#..#...","..###...","########"),
}
KAF = {
 'I': art("......#.",".....#..","..###...",".#......","..###...","......#.",".#####.."),
 'F': art("......#.",".....#..","..###...",".#......","..###...","########"),
 'N': art(".....#..",".....#..",".....#..",".....#..",".....#..","#######."),
 'M': art("....#...","....#...","....#...","....#...","....#...","########"),
}
LAM = {
 'I': art("....#...","....#...","....#...","....#...","....#...","....#...",".#####.."),
 'F': art("##......","##......","##......","##......","##......","########"),
 'N': art("....#...","....#...","....#...","....#...","....#...","#####..."),
 'M': art("....#...","....#...","....#...","....#...","....#...","########"),
}
MEEM = {
 'I': art("","",".###....",".#..#...",".####...","...#....","...#...."),
 'F': art("","","..###...",".#...#..",".#######","...#....","...#...."),
 'N': art("","","..###...",".#...#..","#######."),
 'M': art("","","..##....",".#..#...","########"),
}
HEH = {
 'I': art("","..##....",".#..#...","..##.#..",".#..#...","..##...."),
 'F': art("","",".##.....","#..#....",".##.####"),
 'N': art("","..##....",".#..#...","..##....","#######."),
 'M': art("","...##...","..#..#..","...##...","########"),
}
WAW = {
 'I': art("","","..##....",".#..#...","..###...","....#...","..##...."),
 'F': art("","","...##...","..#..#..","...#####","....#...","..##...."),
}
HAMZA = {'I': art("","","","..###...","....#...","..###...")}
TEHM = {   # teh marbuta
 'I': art("","","","..##....",".#..#...","..##...."),
 'F': art("","","",".##.....","#..#....",".##.####"),
}

def lig(final):
    a = art("","...#.#..","...#.#..","...##...","..##....",".#.#....","#..#....","...#....")
    if final:
        a[5] = list("#..#.###")
    return a

def place(skel, forms_cps, name, extra):
    """forms_cps: dict form letter -> code point; extra: callable(form, art)."""
    for f, cp in forms_cps.items():
        if f not in skel:
            continue
        a = [r[:] for r in skel[f]]
        extra(f, a)
        put(cp, "%s-%s" % (name, f), a)

def forms(iso, fin=None, ini=None, med=None):
    d = {'I': iso}
    if fin: d['F'] = fin
    if ini: d['N'] = ini
    if med: d['M'] = med
    return d

def D(a, spec): return dots(a, spec)

# column of the dot centre per form
def cx_boat(f): return {'I': 3, 'F': 3, 'N': 5, 'M': 3}[f]

# ---- alef family
place(ALEF, forms(0xFE8D, 0xFE8E), 'alef', lambda f, a: None)
def hamza_above(f, a):
    a[0] = list("..##...."); a[1] = list("...#....")
    for r in (2, 3, 4, 5, 6):
        pass
def alef_variant(skel_forms, name, mark):
    for f, cp in skel_forms.items():
        a = [r[:] for r in ALEF[f]]
        # shorten the stem to make room for the mark
        if mark in ('hamza_above', 'madda'):
            a[0] = list("........")
            if mark == 'hamza_above':
                a[0] = list("..##...."); a[1] = list("...#....")
                a[1] = list("...#....")
            else:
                a[0] = list(".#.##..."); a[1] = list("#.#....."); a[1] = list("#.#.....")
            a[1] = a[1] if mark == 'madda' else list("...#....") if f == 'I' else list("....#...")
        else:
            a[7] = list("..##....")
        put(cp, "%s-%s" % (name, f), a)
alef_variant(forms(0xFE83, 0xFE84), 'alef_hamza_above', 'hamza_above')
alef_variant(forms(0xFE81, 0xFE82), 'alef_madda', 'madda')
alef_variant(forms(0xFE87, 0xFE88), 'alef_hamza_below', 'hamza_below')

# ---- beh family
place(BOAT, forms(0xFE8F, 0xFE90, 0xFE91, 0xFE92), 'beh', lambda f, a: D(a, below(1, cx_boat(f))))
place(BOAT, forms(0xFE95, 0xFE96, 0xFE97, 0xFE98), 'teh', lambda f, a: D(a, above(2, cx_boat(f))))
place(BOAT, forms(0xFE99, 0xFE9A, 0xFE9B, 0xFE9C), 'theh', lambda f, a: D(a, above(3, cx_boat(f))))
place(BOAT, forms(0xFB56, 0xFB57, 0xFB58, 0xFB59), 'peh', lambda f, a: D(a, below(3, cx_boat(f))))
place(DEEP, forms(0xFEE5, 0xFEE6, 0xFEE7, 0xFEE8), 'noon', lambda f, a: D(a, above(1, cx_boat(f))))
place(DEEP, forms(0xFEF1, 0xFEF2, 0xFEF3, 0xFEF4), 'yeh', lambda f, a: D(a, below(2, cx_boat(f))))
place(DEEP, forms(0xFEEF, 0xFEF0), 'alef_maksura', lambda f, a: None)
def yeh_hamza(f, a):
    D(a, [(1, cx_boat(f)), (2, cx_boat(f) + 1), (2, cx_boat(f))])
place(DEEP, forms(0xFE89, 0xFE8A, 0xFE8B, 0xFE8C), 'yeh_hamza', yeh_hamza)

# ---- jeem family
def cx_jeem(f): return {'I': 4, 'F': 3, 'N': 3, 'M': 3}[f]
place(JEEM, forms(0xFE9D, 0xFE9E, 0xFE9F, 0xFEA0), 'jeem',
      lambda f, a: D(a, [(4 if f in 'IN' else 5 if f == 'M' else 4, cx_jeem(f) + 1)] if f != 'M' else [(4, 3)]))
place(JEEM, forms(0xFEA1, 0xFEA2, 0xFEA3, 0xFEA4), 'hah', lambda f, a: None)
place(JEEM, forms(0xFEA5, 0xFEA6, 0xFEA7, 0xFEA8), 'khah', lambda f, a: D(a, [(0, cx_jeem(f) + 1)]))
def cheh(f, a):
    sp = {'I': [(6, 3), (7, 2), (7, 4)], 'F': [(6, 4), (7, 3), (7, 5)],
          'N': [(6, 4), (7, 3), (7, 5)], 'M': [(6, 3), (7, 2), (7, 4)]}[f]
    D(a, sp)
place(JEEM, forms(0xFB7A, 0xFB7B, 0xFB7C, 0xFB7D), 'cheh', cheh)

# ---- dal / reh
place(DAL, forms(0xFEA9, 0xFEAA), 'dal', lambda f, a: None)
place(DAL, forms(0xFEAB, 0xFEAC), 'thal', lambda f, a: D(a, [(1, 4)]))
place(REH, forms(0xFEAD, 0xFEAE), 'reh', lambda f, a: None)
place(REH, forms(0xFEAF, 0xFEB0), 'zain', lambda f, a: D(a, [(2, 5)]))
place(REH, forms(0xFB8A, 0xFB8B), 'jeh', lambda f, a: D(a, above(3, 5)))

# ---- seen / sad / tah / ain / feh
place(SEEN, forms(0xFEB1, 0xFEB2, 0xFEB3, 0xFEB4), 'seen', lambda f, a: None)
place(SEEN, forms(0xFEB5, 0xFEB6, 0xFEB7, 0xFEB8), 'sheen', lambda f, a: D(a, above(3, 3)))
place(SAD, forms(0xFEB9, 0xFEBA, 0xFEBB, 0xFEBC), 'sad', lambda f, a: None)
place(SAD, forms(0xFEBD, 0xFEBE, 0xFEBF, 0xFEC0), 'dad', lambda f, a: D(a, [(1, 3)]))
place(TAH, forms(0xFEC1, 0xFEC2, 0xFEC3, 0xFEC4), 'tah', lambda f, a: None)
place(TAH, forms(0xFEC5, 0xFEC6, 0xFEC7, 0xFEC8), 'zah', lambda f, a: D(a, [(1, 6)]))
place(AIN, forms(0xFEC9, 0xFECA, 0xFECB, 0xFECC), 'ain', lambda f, a: None)
place(AIN, forms(0xFECD, 0xFECE, 0xFECF, 0xFED0), 'ghain', lambda f, a: D(a, [(0, 3)]))
place(FEH, forms(0xFED1, 0xFED2, 0xFED3, 0xFED4), 'feh', lambda f, a: D(a, [(0, 3)]))
place(FEH, forms(0xFED5, 0xFED6, 0xFED7, 0xFED8), 'qaf', lambda f, a: D(a, [(0, 2), (0, 4)]))

# ---- kaf / gaf / lam / meem / heh / waw
place(KAF, forms(0xFED9, 0xFEDA, 0xFEDB, 0xFEDC), 'kaf', lambda f, a: None)
place(KAF, forms(0xFB92, 0xFB93, 0xFB94, 0xFB95), 'gaf',
      lambda f, a: D(a, [(2, 4), (2, 5)] if f in 'IF' else [(1, 3), (1, 4)] if f == 'M' else [(1, 3), (1, 4)]))
place(LAM, forms(0xFEDD, 0xFEDE, 0xFEDF, 0xFEE0), 'lam', lambda f, a: None)
place(MEEM, forms(0xFEE1, 0xFEE2, 0xFEE3, 0xFEE4), 'meem', lambda f, a: None)
place(HEH, forms(0xFEE9, 0xFEEA, 0xFEEB, 0xFEEC), 'heh', lambda f, a: None)
place(WAW, forms(0xFEED, 0xFEEE), 'waw', lambda f, a: None)
place(WAW, forms(0xFE85, 0xFE86), 'waw_hamza', lambda f, a: D(a, [(0, 4), (0, 5), (1, 4)]))
place(TEHM, forms(0xFE93, 0xFE94), 'teh_marbuta', lambda f, a: D(a, above(2, 3)))
place(HAMZA, forms(0xFE80), 'hamza', lambda f, a: None)

# ---- lam-alef ligatures
for iso in (0xFEF5, 0xFEF7, 0xFEF9, 0xFEFB):
    for final in (0, 1):
        a = lig(final)
        if iso == 0xFEF5: dots(a, [(0, 3), (0, 5)])           # madda
        if iso == 0xFEF7: dots(a, [(0, 5), (0, 6)])           # hamza above
        if iso == 0xFEF9: dots(a, [(7, 4), (7, 5)])           # hamza below
        put(iso + final, "lam_alef%s" % (" final" if final else ""), a)


# ---- Hebrew (no joining: one form per letter, cap height rows 1-6, finals descend to row 7)
HEBREW = [
 (0x05D0,'alef',   ["#....#..",".#..#.#.","..##.#..","..##.#..",".#.#.#..","#....#.."]),
 (0x05D1,'bet',    [".#####..","......#.","......#.","......#.",".######."]),
 (0x05D2,'gimel',  ["...###..","......#.","......#.",".....##.","....#.#.","...#..#."]),
 (0x05D3,'dalet',  [".######.","......#.","......#.","......#.","......#.","......#."]),
 (0x05D4,'he',     [".######.","......#.",".#....#.",".#....#.",".#....#.",".#....#."]),
 (0x05D5,'vav',    ["...###..","....#...","....#...","....#...","....#...","....#..."]),
 (0x05D6,'zayin',  ["..####..","....#...","....#...","....#...","....#...","....#..."]),
 (0x05D7,'het',    [".######.",".#....#.",".#....#.",".#....#.",".#....#.",".#....#."]),
 (0x05D8,'tet',    [".#...#..",".#...##.",".#....#.",".#....#.",".#...##.",".#####.."]),
 (0x05D9,'yod',    ["..##....","...#....","...#...."]),
 (0x05DA,'kaf_final', [".######.","......#.","......#.","......#.","......#.","......#.","......#."]),
 (0x05DB,'kaf',    ["..####..",".#....#.","......#.",".#....#.","..####.."]),
 (0x05DC,'lamed',  ["#.......","#.......","######..",".....#..","....#...","..###..."]),
 (0x05DD,'mem_final', [".#####..",".#...#..",".#...#..",".#...#..",".#####.."]),
 (0x05DE,'mem',    ["..####..",".#....#.",".#....#.",".#...##.","..#####."]),
 (0x05DF,'nun_final', ["...###..","......#.","......#.","......#.","......#.","......#.","......#."]),
 (0x05E0,'nun',    ["...###..","......#.","......#.","......#.",".#####.."]),
 (0x05E1,'samekh', ["..####..",".#....#.",".#....#.",".#....#.","..####.."]),
 (0x05E2,'ayin',   ["#.....#.","#.....#.","#....#..","#...#...",".###...."]),
 (0x05E3,'pe_final', [".#####..","#.....#.","#..##.#.","#.....#.","......#.","......#."]),
 (0x05E4,'pe',     [".#####..","#.....#.","#..##.#.","#.....#.","#...###."]),
 (0x05E5,'tsadi_final', ["#....#..",".#..#...","..##....","..#.....","..#.....","..#....."]),
 (0x05E6,'tsadi',  ["#....#..",".#..#...","..#.#...","..##.#..",".#...#..","######.."]),
 (0x05E7,'qof',    [".######.",".#....#.",".#....#.","..#...#.","..#.....","..#....."]),
 (0x05E8,'resh',   [".#####..","......#.","......#.","......#.","......#.","......#."]),
 (0x05E9,'shin',   ["#..#..#.","#..#..#.","#..#..#.","##.#.##.",".#####.."]),
 (0x05EA,'tav',    [".######.",".#....#.",".#....#.",".#....#.",".#....#.","##...##."]),
]
for cp, name, rows in HEBREW:
    put(cp, 'hebrew_' + name, art("", *rows))
put(0x05BE, 'hebrew_maqaf', art("","","","...####."))

# ---- punctuation / tatweel
put(0x060C, 'comma', art("","","","","...##...","...#....","..#....."))
put(0x061B, 'semicolon', art("","","...##...","...##...","........","...##...","...#....","..#....."))
put(0x061F, 'question', art("..####..",".##..##.",".....##.","...###..","...##...","........","...##..."))
put(0x0640, 'tatweel', art("","","","","","########"))

def c_entries():
    out = []
    for cp, (name, rows) in sorted(G.items()):
        b = [sum(1 << (7 - i) for i, c in enumerate(r) if c == '#') for r in rows]
        out.append("    {0x%04X, {%s}}, /* arabic %s */" % (cp, ", ".join("0x%02X" % x for x in b), name))
    return "\n".join(out) + "\n"

if __name__ == "__main__":
    if "--preview" in sys.argv:
        items = sorted(G.items())
        for i in range(0, len(items), 10):
            grp = items[i:i + 10]
            print("  ".join(("%04X" % cp + " " + n[:7]).ljust(11) for cp, (n, _) in grp))
            for r in range(8):
                print("  ".join(rows[r].replace('.', ' ').replace('#', '█').ljust(11) for _, (_, rows) in grp))
            print()
    else:
        out = pathlib.Path(__file__).resolve().parent.parent / "src/kernel/drivers/display/font_arabic.inc"
        out.write_text("/* Generated by tools/gen_arabic_glyphs.py - do not edit. */\n" + c_entries())
        print("wrote", out, len(G), "glyphs")
