#ifndef SYSTEM_UTF8_H
#define SYSTEM_UTF8_H
/* Dependency-free UTF-8 helpers shared by the kernel, shell and apps. */

/* A text field accepts printable ASCII plus every byte of a multibyte
 * sequence (keys arrive one UTF-8 byte at a time). */
static inline int utf8_is_text_byte(unsigned char c) {
    return (c >= 32 && c < 127) || c >= 0x80;
}
static inline int utf8_is_continuation(unsigned char c) {
    return (c & 0xC0) == 0x80;
}
/* Encode a code point into out[4]; returns the byte count (0 if invalid). */
static inline unsigned utf8_encode(unsigned cp, char* out) {
    if (cp < 0x80) { out[0] = (char)cp; return 1; }
    if (cp < 0x800) { out[0] = (char)(0xC0 | (cp >> 6)); out[1] = (char)(0x80 | (cp & 0x3F)); return 2; }
    if (cp >= 0xD800 && cp < 0xE000) return 0;
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12)); out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F)); return 3;
    }
    if (cp < 0x110000) {
        out[0] = (char)(0xF0 | (cp >> 18)); out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        out[2] = (char)(0x80 | ((cp >> 6) & 0x3F)); out[3] = (char)(0x80 | (cp & 0x3F)); return 4;
    }
    return 0;
}
/* Bytes in the last character of buf[0..length): what Backspace removes. */
static inline unsigned utf8_last_length(const char* buf, unsigned length) {
    unsigned n = 0;
    while (n < length && n < 4 && utf8_is_continuation((unsigned char)buf[length - 1 - n])) n++;
    return n < length ? n + 1 : length;
}
/* Byte offset of the character boundary before / after `index`. */
static inline unsigned utf8_prev_index(const char* buf, unsigned index) {
    if (!index) return 0;
    do index--; while (index && utf8_is_continuation((unsigned char)buf[index]));
    return index;
}
static inline unsigned utf8_next_index(const char* buf, unsigned index, unsigned length) {
    if (index >= length) return length;
    do index++; while (index < length && utf8_is_continuation((unsigned char)buf[index]));
    return index;
}
#endif
