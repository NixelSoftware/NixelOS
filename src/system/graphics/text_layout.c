#include "text_layout.h"

static uint32_t decode_utf8(const char* text, uint32_t remaining, uint32_t* consumed) {
    const uint8_t* s = (const uint8_t*)text;
    *consumed = 0;
    if (!remaining || !s[0]) return 0;
    if (s[0] < 0x80) { *consumed = 1; return s[0]; }

    uint32_t codepoint = 0, need = 0;
    if ((s[0] & 0xE0) == 0xC0) { codepoint = s[0] & 0x1F; need = 1; }
    else if ((s[0] & 0xF0) == 0xE0) { codepoint = s[0] & 0x0F; need = 2; }
    else if ((s[0] & 0xF8) == 0xF0) { codepoint = s[0] & 0x07; need = 3; }
    else { *consumed = 1; return '?'; }
    if (remaining < need + 1u) { *consumed = 1; return '?'; }
    for (uint32_t i = 1; i <= need; i++) {
        if ((s[i] & 0xC0) != 0x80) { *consumed = 1; return '?'; }
        codepoint = (codepoint << 6) | (s[i] & 0x3F);
    }
    *consumed = need + 1u;
    return codepoint;
}

int text_utf8_length(const char* text) {
    if (!text) return 0;
    uint32_t offset = 0;
    int count = 0;
    while (text[offset]) {
        uint32_t used = 0;
        decode_utf8(text + offset, ~0u, &used);
        if (!used) break;
        offset += used;
        count++;
    }
    return count;
}

static int whitespace(uint32_t ch) {
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}


/* ------------------------------------------------------------------------
 * Arabic shaping and bidirectional reordering.
 *
 * Layout works in logical order, one cell per code point. Finished lines are
 * buffered. A line with no Arabic-block text is emitted untouched; otherwise
 * it is shaped into Arabic Presentation Forms, reordered visually (a
 * simplified UAX #9) and then emitted.
 * ---------------------------------------------------------------------- */
enum { JOIN_NONE = 0, JOIN_RIGHT = 1, JOIN_DUAL = 2 };
typedef struct { uint16_t base, iso, fin, ini, med; uint8_t join; } shape_t;
static const shape_t shapes[] = {
    {0x0621, 0xFE80, 0,      0,      0,      JOIN_NONE},
    {0x0622, 0xFE81, 0xFE82, 0,      0,      JOIN_RIGHT},
    {0x0623, 0xFE83, 0xFE84, 0,      0,      JOIN_RIGHT},
    {0x0624, 0xFE85, 0xFE86, 0,      0,      JOIN_RIGHT},
    {0x0625, 0xFE87, 0xFE88, 0,      0,      JOIN_RIGHT},
    {0x0626, 0xFE89, 0xFE8A, 0xFE8B, 0xFE8C, JOIN_DUAL},
    {0x0627, 0xFE8D, 0xFE8E, 0,      0,      JOIN_RIGHT},
    {0x0628, 0xFE8F, 0xFE90, 0xFE91, 0xFE92, JOIN_DUAL},
    {0x0629, 0xFE93, 0xFE94, 0,      0,      JOIN_RIGHT},
    {0x062A, 0xFE95, 0xFE96, 0xFE97, 0xFE98, JOIN_DUAL},
    {0x062B, 0xFE99, 0xFE9A, 0xFE9B, 0xFE9C, JOIN_DUAL},
    {0x062C, 0xFE9D, 0xFE9E, 0xFE9F, 0xFEA0, JOIN_DUAL},
    {0x062D, 0xFEA1, 0xFEA2, 0xFEA3, 0xFEA4, JOIN_DUAL},
    {0x062E, 0xFEA5, 0xFEA6, 0xFEA7, 0xFEA8, JOIN_DUAL},
    {0x062F, 0xFEA9, 0xFEAA, 0,      0,      JOIN_RIGHT},
    {0x0630, 0xFEAB, 0xFEAC, 0,      0,      JOIN_RIGHT},
    {0x0631, 0xFEAD, 0xFEAE, 0,      0,      JOIN_RIGHT},
    {0x0632, 0xFEAF, 0xFEB0, 0,      0,      JOIN_RIGHT},
    {0x0633, 0xFEB1, 0xFEB2, 0xFEB3, 0xFEB4, JOIN_DUAL},
    {0x0634, 0xFEB5, 0xFEB6, 0xFEB7, 0xFEB8, JOIN_DUAL},
    {0x0635, 0xFEB9, 0xFEBA, 0xFEBB, 0xFEBC, JOIN_DUAL},
    {0x0636, 0xFEBD, 0xFEBE, 0xFEBF, 0xFEC0, JOIN_DUAL},
    {0x0637, 0xFEC1, 0xFEC2, 0xFEC3, 0xFEC4, JOIN_DUAL},
    {0x0638, 0xFEC5, 0xFEC6, 0xFEC7, 0xFEC8, JOIN_DUAL},
    {0x0639, 0xFEC9, 0xFECA, 0xFECB, 0xFECC, JOIN_DUAL},
    {0x063A, 0xFECD, 0xFECE, 0xFECF, 0xFED0, JOIN_DUAL},
    {0x0641, 0xFED1, 0xFED2, 0xFED3, 0xFED4, JOIN_DUAL},
    {0x0642, 0xFED5, 0xFED6, 0xFED7, 0xFED8, JOIN_DUAL},
    {0x0643, 0xFED9, 0xFEDA, 0xFEDB, 0xFEDC, JOIN_DUAL},
    {0x0644, 0xFEDD, 0xFEDE, 0xFEDF, 0xFEE0, JOIN_DUAL},
    {0x0645, 0xFEE1, 0xFEE2, 0xFEE3, 0xFEE4, JOIN_DUAL},
    {0x0646, 0xFEE5, 0xFEE6, 0xFEE7, 0xFEE8, JOIN_DUAL},
    {0x0647, 0xFEE9, 0xFEEA, 0xFEEB, 0xFEEC, JOIN_DUAL},
    {0x0648, 0xFEED, 0xFEEE, 0,      0,      JOIN_RIGHT},
    {0x0649, 0xFEEF, 0xFEF0, 0,      0,      JOIN_RIGHT},
    {0x064A, 0xFEF1, 0xFEF2, 0xFEF3, 0xFEF4, JOIN_DUAL},
    /* Persian additions; kaf and yeh share the Arabic shapes. */
    {0x067E, 0xFB56, 0xFB57, 0xFB58, 0xFB59, JOIN_DUAL},
    {0x0686, 0xFB7A, 0xFB7B, 0xFB7C, 0xFB7D, JOIN_DUAL},
    {0x0698, 0xFB8A, 0xFB8B, 0,      0,      JOIN_RIGHT},
    {0x06A9, 0xFED9, 0xFEDA, 0xFEDB, 0xFEDC, JOIN_DUAL},
    {0x06AF, 0xFB92, 0xFB93, 0xFB94, 0xFB95, JOIN_DUAL},
    {0x06CC, 0xFEEF, 0xFEF0, 0xFEF3, 0xFEF4, JOIN_DUAL},
};
#define SHAPE_COUNT ((unsigned)(sizeof(shapes) / sizeof(shapes[0])))

static const shape_t* shape_for(uint32_t cp) {
    if (cp < 0x0621 || cp > 0x06CC) return 0;
    unsigned lo = 0, hi = SHAPE_COUNT;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        if (shapes[mid].base == cp) return &shapes[mid];
        if (shapes[mid].base < cp) lo = mid + 1; else hi = mid;
    }
    return 0;
}

/* Isolated presentation form of a bare Arabic/Persian letter, or 0. */
uint32_t text_arabic_isolated(uint32_t cp) {
    const shape_t* sh = shape_for(cp);
    return sh ? sh->iso : 0;
}

static int in_arabic_block(uint32_t c) {
    return (c >= 0x0590 && c <= 0x05FF) || (c >= 0x0600 && c <= 0x06FF) || (c >= 0x0750 && c <= 0x077F) ||
           (c >= 0xFB50 && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFF);
}
static int skipped(uint32_t c) {   /* takes no cell: marks, ZWJ, ZWNJ */
    return (c >= 0x0591 && c <= 0x05BD) || c == 0x05BF || (c >= 0x05C1 && c <= 0x05C7) ||
           (c >= 0x064B && c <= 0x065F) || c == 0x0670 ||
           (c >= 0x06D6 && c <= 0x06ED) || c == 0x200C || c == 0x200D;
}
static int is_lamalef_iso(uint32_t c) {
    return c == 0xFEF5 || c == 0xFEF7 || c == 0xFEF9 || c == 0xFEFB;
}
static int joins_next(uint32_t c) {   /* connects to the letter on its left */
    const shape_t* sh = shape_for(c);
    return sh && sh->join == JOIN_DUAL;
}
static int joins_prev(uint32_t c) {   /* connects to the letter on its right */
    const shape_t* sh = shape_for(c);
    return (sh && sh->join != JOIN_NONE) || is_lamalef_iso(c);
}

#define LINE_CELLS 192
typedef struct {
    uint32_t cp[LINE_CELLS];
    uint32_t count;
    int32_t x0, y, gw;
    uint8_t arabic;
} line_t;

/* Logical text -> shaped code points. Returns the new length. */
static uint32_t shape_line(const uint32_t* src, uint32_t n, uint32_t* out) {
    uint32_t m = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t c = src[i];
        if (skipped(c)) continue;
        /* Neighbours for joining; marks and ZWJ are transparent, ZWNJ breaks. */
        int prev_joins = 0, next_joins = 0;
        for (int32_t p = (int32_t)i - 1; p >= 0; p--) {
            uint32_t q = src[p];
            if (q == 0x200C) break;
            if (skipped(q)) continue;
            prev_joins = joins_next(q);
            break;
        }
        uint32_t nx = i + 1;
        for (; nx < n; nx++) {
            uint32_t q = src[nx];
            if (q == 0x200C) { nx = n; break; }
            if (!skipped(q)) break;
        }
        if (nx < n) next_joins = joins_prev(src[nx]);

        const shape_t* sh = shape_for(c);
        if (sh) {
            if (c == 0x0644 && nx < n) {   /* lam + alef -> one ligature cell */
                uint32_t a = src[nx], lig = 0;
                if (a == 0x0622) lig = 0xFEF5;
                else if (a == 0x0623) lig = 0xFEF7;
                else if (a == 0x0625) lig = 0xFEF9;
                else if (a == 0x0627) lig = 0xFEFB;
                if (lig) {
                    out[m++] = prev_joins ? lig + 1 : lig;
                    i = nx;
                    continue;
                }
            }
            uint32_t form = sh->iso;
            if (sh->join == JOIN_DUAL) {
                if (prev_joins && next_joins) form = sh->med;
                else if (prev_joins) form = sh->fin;
                else if (next_joins) form = sh->ini;
            } else if (sh->join == JOIN_RIGHT && prev_joins) {
                form = sh->fin;
            }
            out[m++] = form ? form : sh->iso;
        } else if (is_lamalef_iso(c)) {
            out[m++] = prev_joins ? c + 1 : c;
        } else if (c >= 0x0660 && c <= 0x0669) {
            out[m++] = '0' + (c - 0x0660);
        } else if (c >= 0x06F0 && c <= 0x06F9) {
            out[m++] = '0' + (c - 0x06F0);
        } else {
            out[m++] = c;
        }
    }
    return m;
}

enum { BIDI_L, BIDI_R, BIDI_EN, BIDI_N };
static int bidi_class(uint32_t c) {
    if (c >= '0' && c <= '9') return BIDI_EN;
    if (c < 0x80) return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ? BIDI_L : BIDI_N;
    if (c == 0x060C || c == 0x061B || c == 0x061F || c == 0x0640) return BIDI_N;
    if (in_arabic_block(c)) return BIDI_R;
    if (c <= 0xBF || (c >= 0x2000 && c <= 0x206F) || (c >= 0x20A0 && c <= 0x20CF) ||
        (c >= 0x2190 && c <= 0x23FF)) return BIDI_N;
    return BIDI_L;
}

static uint32_t mirror(uint32_t c) {
    switch (c) {
        case '(': return ')'; case ')': return '(';
        case '[': return ']'; case ']': return '[';
        case '{': return '}'; case '}': return '{';
        case '<': return '>'; case '>': return '<';
        case 0xAB: return 0xBB; case 0xBB: return 0xAB;
        default: return c;
    }
}

static void reverse_run(uint32_t* cp, uint8_t* lvl, uint32_t a, uint32_t b) {
    while (a + 1 < b) {
        b--;
        uint32_t t = cp[a]; cp[a] = cp[b]; cp[b] = t;
        uint8_t l = lvl[a]; lvl[a] = lvl[b]; lvl[b] = l;
        a++;
    }
}

/* Simplified UAX #9: resolve levels, then reverse runs from the highest level down. */
static void bidi_reorder(uint32_t* cp, uint32_t n) {
    uint8_t cls[LINE_CELLS], lvl[LINE_CELLS];
    int base = 0;
    for (uint32_t i = 0; i < n; i++) {
        cls[i] = (uint8_t)bidi_class(cp[i]);
    }
    for (uint32_t i = 0; i < n; i++)
        if (cls[i] == BIDI_L || cls[i] == BIDI_R) { base = cls[i] == BIDI_R; break; }
    int last_strong_r = base;
    for (uint32_t i = 0; i < n; i++) {
        switch (cls[i]) {
            case BIDI_R: lvl[i] = 1; last_strong_r = 1; break;
            case BIDI_L: lvl[i] = base ? 2 : 0; last_strong_r = 0; break;
            case BIDI_EN: lvl[i] = (base || last_strong_r) ? 2 : 0; break;
            default: lvl[i] = 255; break;
        }
    }
    for (uint32_t i = 0; i < n;) {
        if (lvl[i] != 255) { i++; continue; }
        uint32_t j = i;
        while (j < n && lvl[j] == 255) j++;
        int left_r = i == 0 ? base : cls[i - 1] != BIDI_L;
        int right_r = j == n ? base : cls[j] != BIDI_L;
        uint8_t level = (uint8_t)base;
        if (left_r == right_r) level = left_r ? 1 : (base ? 2 : 0);
        for (uint32_t k = i; k < j; k++) lvl[k] = level;
        i = j;
    }
    uint8_t max = 0;
    for (uint32_t i = 0; i < n; i++) if (lvl[i] > max) max = lvl[i];
    for (uint8_t level = max; level >= 1; level--) {
        for (uint32_t i = 0; i < n;) {
            if (lvl[i] < level) { i++; continue; }
            uint32_t j = i;
            while (j < n && lvl[j] >= level) j++;
            reverse_run(cp, lvl, i, j);
            i = j;
        }
    }
    for (uint32_t i = 0; i < n; i++) if (lvl[i] & 1) cp[i] = mirror(cp[i]);
}

static void line_flush(line_t* ln, text_glyph_fn glyph, void* context) {
    if (!ln->count) return;
    uint32_t shaped[LINE_CELLS];
    const uint32_t* cells = ln->cp;
    uint32_t n = ln->count;
    if (ln->arabic) {
        n = shape_line(ln->cp, n, shaped);
        bidi_reorder(shaped, n);
        cells = shaped;
    }
    for (uint32_t i = 0; i < n; i++)
        if (!whitespace(cells[i])) glyph(context, ln->x0 + (int32_t)i * ln->gw, ln->y, cells[i]);
    ln->count = 0;
    ln->arabic = 0;
}

static void line_put(line_t* ln, text_glyph_fn glyph, void* context,
                     int32_t x, int32_t y, uint32_t ch) {
    if (ln->count == LINE_CELLS ||
        (ln->count && (y != ln->y || x != ln->x0 + (int32_t)ln->count * ln->gw)))
        line_flush(ln, glyph, context);
    if (!ln->count) { ln->x0 = x; ln->y = y; }
    ln->cp[ln->count++] = ch;
    if (in_arabic_block(ch) || ch == 0x200C || ch == 0x200D) ln->arabic = 1;
}

static void layout_body(line_t* ln, const char* text, uint32_t limit, int32_t x, int32_t y,
                        text_rect_t bounds, int32_t gw, int32_t gh, int32_t line_height,
                        text_glyph_fn glyph, void* context) {
    if (!text || !glyph || gw <= 0 || gh <= 0 || line_height < gh ||
        bounds.right <= bounds.left || bounds.bottom <= bounds.top) return;
    if (x < bounds.left) x = bounds.left;
    if (y < bounds.top) y = bounds.top;
    if (x >= bounds.right || y >= bounds.bottom ||
        gw > bounds.right - x || gh > bounds.bottom - y) return;
    int32_t anchor = x;
    uint32_t columns = (uint32_t)(bounds.right - anchor) / (uint32_t)gw;
    int word_start = 1, skip_space = 0;
    for (uint32_t i = 0; i < limit && text[i];) {
        uint32_t used = 0;
        uint32_t ch = decode_utf8(text + i, limit - i, &used);
        if (!used) break;
        i += used;
        if (ch == '\r') continue;
        if (skip_space && (ch == ' ' || ch == '\t')) continue;
        skip_space = 0;
        if (ch == '\n') {
            if (line_height > bounds.bottom - y) return;
            line_flush(ln, glyph, context);
            x = anchor; y += line_height; word_start = 1;
            if (gh > bounds.bottom - y) return;
            continue;
        }
        if (word_start && !whitespace(ch) && x > anchor) {
            uint32_t word_start_byte = i - used;
            uint32_t length = 0, offset = 0;
            while (word_start_byte + offset < limit && text[word_start_byte + offset] &&
                   length <= columns) {
                uint32_t inner = 0;
                uint32_t next = decode_utf8(text + word_start_byte + offset,
                                            limit - word_start_byte - offset, &inner);
                if (!inner || whitespace(next)) break;
                offset += inner;
                length++;
            }
            if (length <= columns && length > (uint32_t)(bounds.right - x) / (uint32_t)gw) {
                if (line_height > bounds.bottom - y) return;
                line_flush(ln, glyph, context);
                x = anchor; y += line_height;
            }
        }
        unsigned repeat = ch == '\t' ? 4u - (unsigned)((x - anchor) / gw) % 4u : 1u;
        for (unsigned j = 0; j < repeat; j++) {
            if (gw > bounds.right - x) {
                /* Leave a trailing separator pending at the edge. The next
                 * word or explicit newline advances exactly one line. */
                if (whitespace(ch)) { skip_space = 1; break; }
                if (line_height > bounds.bottom - y) return;
                line_flush(ln, glyph, context);
                x = anchor; y += line_height;
            }
            if (gh > bounds.bottom - y) return;
            line_put(ln, glyph, context, x, y, ch == '\t' ? ' ' : ch);
            x += gw;
        }
        word_start = whitespace(ch);
    }
}

void text_layout_draw(const char* text, uint32_t limit, int32_t x, int32_t y,
                      text_rect_t bounds, int32_t gw, int32_t gh, int32_t line_height,
                      text_glyph_fn glyph, void* context) {
    line_t ln;
    ln.count = 0; ln.arabic = 0; ln.x0 = ln.y = 0; ln.gw = gw;
    layout_body(&ln, text, limit, x, y, bounds, gw, gh, line_height, glyph, context);
    line_flush(&ln, glyph, context);
}
