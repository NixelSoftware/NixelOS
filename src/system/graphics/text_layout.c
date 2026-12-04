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

void text_layout_draw(const char* text, uint32_t limit, int32_t x, int32_t y,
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
                x = anchor; y += line_height;
            }
            if (gh > bounds.bottom - y) return;
            if (!whitespace(ch)) glyph(context, x, y, ch);
            x += gw;
        }
        word_start = whitespace(ch);
    }
}
