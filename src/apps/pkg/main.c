#include "../../kernel/types.h"
#include "../../system/user/sys_api.h"

#ifndef PKG_REPO_HOST
#define PKG_REPO_HOST "pkg.nixelos.org"
#endif
#ifndef PKG_REPO_BASE
#define PKG_REPO_BASE "/repo"
#endif
#ifndef PKG_ARCH
#if defined(__arm__) || defined(NIXEL_ARM)
#define PKG_ARCH "arm"
#else
#define PKG_ARCH "x86"
#endif
#endif

#define REPO_HOST       PKG_REPO_HOST
#define HTTP_PORT       80u
#define INDEX_REMOTE    PKG_REPO_BASE "/index.db"
#define LOCAL_DIR       "/var/lib/nixel/pkg"
#define CACHE_DIR       "/var/lib/nixel/pkg/cache"
#define LOCAL_INDEX     "/var/lib/nixel/pkg/index.db"
#define LOCAL_DB        "/var/lib/nixel/pkg/installed.db"

#define MAX_NET         (512u * 1024u)
#define MAX_INDEX       (256u * 1024u)
#define MAX_DB          (64u * 1024u)
#define MAX_HEADER      4096u
#define MAX_INSTALLED   256u
#define PKG_MAX_FILES   16u
#define MAX_PACKAGE_BYTES (16u * 1024u * 1024u)
#define MAX_FILE_BYTES  (8u * 1024u * 1024u)
#define MAX_HTTP_HEADER 2048u

#define PKG_VERSION     "1.0.1"

typedef struct {
    char name[33];
    char version[20];
    char arch[12];
    uint32_t size;
    uint32_t hash;
    char summary[96];
    char path[128];
} pkg_entry_t;

typedef struct {
    char target[128];
    uint32_t mode;
    uint32_t size;
    uint32_t hash;
    uint32_t offset;
} pkg_file_t;

typedef struct {
    pkg_entry_t entry;
    uint32_t file_count;
    pkg_file_t files[PKG_MAX_FILES];
    uint32_t payload_offset;
    uint32_t payload_length;
} pkg_package_t;

static uint8_t netbuf[MAX_NET];
static char indexbuf[MAX_INDEX];
static char dbbuf[MAX_DB];
static char outbuf[MAX_DB];
static char argument_copy[256];

static void print_bytes(const char* text, uint32_t length) {
    while (length) {
        uint32_t chunk = length > 256u ? 256u : length;
        sys_write(text, chunk);
        text += chunk;
        length -= chunk;
    }
}

static void print(const char* text) {
    uint32_t length = 0;
    while (text[length]) length++;
    print_bytes(text, length);
}

static void print_u32(uint32_t value) {
    char digits[11];
    uint32_t count = 0;
    if (!value) { print("0"); return; }
    while (value && count < sizeof(digits)) {
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    }
    while (count) print_bytes(&digits[--count], 1);
}

static void print_hash(uint32_t value) {
    static const char hex[] = "0123456789abcdef";
    char out[10];
    out[0] = '0'; out[1] = 'x';
    for (int i = 0; i < 8; i++) out[2 + i] = hex[(value >> (28 - i * 4)) & 15u];
    print_bytes(out, 10);
}

static void print_padded(const char* text, uint32_t width) {
    uint32_t length = 0;
    while (text[length]) length++;
    print_bytes(text, length);
    while (length < width) { print_bytes(" ", 1); length++; }
}

static int text_equal(const char* a, const char* b) {
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static int text_equal_n(const char* a, const char* b, uint32_t length) {
    for (uint32_t i = 0; i < length; i++)
        if (a[i] != b[i]) return 0;
    return 1;
}

static uint32_t text_length(const char* text) {
    uint32_t length = 0;
    while (text[length]) length++;
    return length;
}

static void copy_text(char* out, uint32_t capacity, const char* in) {
    uint32_t i = 0;
    while (in[i] && i + 1u < capacity) { out[i] = in[i]; i++; }
    out[i] = 0;
}

static uint32_t hex_value(const char* text, uint32_t length) {
    uint32_t value = 0;
    uint32_t start = 0;
    if (length > 2u && text[0] == '0' && (text[1] == 'x' || text[1] == 'X'))
        start = 2;
    for (uint32_t i = start; i < length; i++) {
        char c = text[i];
        uint32_t digit;
        if (c >= '0' && c <= '9') digit = (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f') digit = (uint32_t)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') digit = (uint32_t)(c - 'A' + 10);
        else break;
        value = (value << 4) | digit;
    }
    return value;
}

static uint32_t decimal_value(const char* text, uint32_t length) {
    uint32_t value = 0;
    for (uint32_t i = 0; i < length; i++) {
        if (text[i] < '0' || text[i] > '9') break;
        value = value * 10u + (uint32_t)(text[i] - '0');
    }
    return value;
}

static int lower(char c) {
    return (c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : c;
}

static int contains_ci(const char* haystack, uint32_t haystack_len,
                       const char* needle) {
    uint32_t needle_len = text_length(needle);
    if (!needle_len || needle_len > haystack_len) return 0;
    for (uint32_t i = 0; i + needle_len <= haystack_len; i++) {
        uint32_t j = 0;
        while (j < needle_len && lower(haystack[i + j]) == lower(needle[j])) j++;
        if (j == needle_len) return 1;
    }
    return 0;
}

static uint32_t fnv1a(const uint8_t* data, uint32_t length) {
    uint32_t hash = 2166136261u;
    for (uint32_t i = 0; i < length; i++) {
        hash ^= data[i];
        hash *= 16777619u;
    }
    return hash;
}

static int version_newer(const char* a, const char* b) {
    uint32_t ai = 0, bi = 0;
    while (a[ai] || b[bi]) {
        uint32_t av = 0, bv = 0;
        while (a[ai] >= '0' && a[ai] <= '9') av = av * 10u + (uint32_t)(a[ai++] - '0');
        while (b[bi] >= '0' && b[bi] <= '9') bv = bv * 10u + (uint32_t)(b[bi++] - '0');
        if (av != bv) return av > bv;
        if (a[ai] == '.') ai++;
        if (b[bi] == '.') bi++;
        if (!a[ai] && !b[bi]) break;

        if ((a[ai] && a[ai] != '.') || (b[bi] && b[bi] != '.')) {
            while (a[ai] && a[ai] != '.') ai++;
            while (b[bi] && b[bi] != '.') bi++;
            if (a[ai] == '.') ai++;
            if (b[bi] == '.') bi++;
        }
    }
    return 0;
}

static int split_field(const char* line, uint32_t length, int index,
                       char* out, uint32_t capacity) {
    uint32_t pos = 0;
    int field = 0;
    for (;;) {
        uint32_t start = pos;
        while (pos < length && line[pos] != '|') pos++;
        if (field == index) {
            uint32_t n = pos - start;
            if (n >= capacity) n = capacity - 1u;
            for (uint32_t i = 0; i < n; i++) out[i] = line[start + i];
            out[n] = 0;
            return 1;
        }
        field++;
        if (pos >= length) return 0;
        pos++;
    }
}

static int parse_index_line(const char* line, uint32_t length, pkg_entry_t* entry) {
    char size[16], hash[16];
    if (!split_field(line, length, 0, entry->name, sizeof(entry->name)) ||
        !split_field(line, length, 1, entry->version, sizeof(entry->version)) ||
        !split_field(line, length, 2, entry->arch, sizeof(entry->arch)) ||
        !split_field(line, length, 3, size, sizeof(size)) ||
        !split_field(line, length, 4, hash, sizeof(hash)) ||
        !split_field(line, length, 5, entry->summary, sizeof(entry->summary)) ||
        !split_field(line, length, 6, entry->path, sizeof(entry->path)))
        return 0;
    entry->size = decimal_value(size, text_length(size));
    entry->hash = hex_value(hash, text_length(hash));
    return entry->name[0] && entry->path[0];
}

static uint32_t next_line(const char* buffer, uint32_t length, uint32_t pos,
                          uint32_t* end) {
    uint32_t start = pos;
    while (pos < length && buffer[pos] != '\n') pos++;
    *end = pos;
    if (pos < length) pos++;
    if (*end > start && buffer[*end - 1] == '\r') (*end)--;
    return pos;
}

static int index_find(const char* buffer, uint32_t length, const char* name,
                      const char* arch, pkg_entry_t* entry) {
    uint32_t pos = 0;
    while (pos < length) {
        uint32_t start = pos, end;
        pos = next_line(buffer, length, pos, &end);
        if (end == start || buffer[start] == '#') continue;
        if (end - start >= 6 && text_equal_n(buffer + start, "NXIDX1", 6)) continue;
        if (parse_index_line(buffer + start, end - start, entry) &&
            text_equal(entry->name, name) &&
            (!arch || text_equal(entry->arch, arch)))
            return 1;
    }
    return 0;
}

static uint32_t index_count(const char* buffer, uint32_t length, const char* arch) {
    uint32_t pos = 0, count = 0;
    while (pos < length) {
        uint32_t start = pos, end;
        pos = next_line(buffer, length, pos, &end);
        if (end == start || buffer[start] == '#') continue;
        if (end - start >= 6 && text_equal_n(buffer + start, "NXIDX1", 6)) continue;
        pkg_entry_t entry;
        if (parse_index_line(buffer + start, end - start, &entry) &&
            text_equal(entry.arch, arch))
            count++;
    }
    return count;
}

static int header_value(const char* header, const char* key,
                        char* out, uint32_t capacity) {
    uint32_t key_length = text_length(key);
    uint32_t pos = 0;
    while (header[pos]) {
        uint32_t start = pos;
        while (header[pos] && header[pos] != '\n') pos++;
        uint32_t end = pos;
        if (pos < 0x7fffffffu && header[pos] == '\n') pos++;
        if (end > start && header[end - 1] == '\r') end--;
        if (end > start + key_length && header[start + key_length] == '=' &&
            text_equal_n(header + start, key, key_length)) {
            uint32_t n = end - start - key_length - 1u;
            if (n >= capacity) n = capacity - 1u;
            for (uint32_t i = 0; i < n; i++) out[i] = header[start + key_length + 1u + i];
            out[n] = 0;
            return 1;
        }
    }
    return 0;
}

static uint32_t parse_mode_text(const char* text) {
    uint32_t mode = 0;
    if (!text[0]) return 0;
    for (uint32_t i = 0; text[i]; i++) {
        if (text[i] < '0' || text[i] > '7') return 0;
        mode = (mode << 3) | (uint32_t)(text[i] - '0');
    }
    return mode;
}

static int parse_file_line(const char* line, uint32_t length, pkg_file_t* file) {
    char mode_text[8], size_text[16], hash_text[16], offset_text[16];
    if (!split_field(line, length, 0, file->target, sizeof(file->target)) ||
        !split_field(line, length, 1, mode_text, sizeof(mode_text)) ||
        !split_field(line, length, 2, size_text, sizeof(size_text)) ||
        !split_field(line, length, 3, hash_text, sizeof(hash_text)) ||
        !split_field(line, length, 4, offset_text, sizeof(offset_text)))
        return 0;
    file->mode = parse_mode_text(mode_text);
    if (!file->mode) file->mode = 0755u;
    file->size = decimal_value(size_text, text_length(size_text));
    file->hash = hex_value(hash_text, text_length(hash_text));
    file->offset = decimal_value(offset_text, text_length(offset_text));
    return 1;
}

static int parse_package(const uint8_t* data, uint32_t length, pkg_package_t* package) {
    char header[MAX_HEADER];
    uint32_t header_length = 0;
    uint32_t payload = 0;
    int found = 0;

    for (uint32_t i = 0; i + 1u < length; i++) {
        if (data[i] == '\n' && data[i + 1] == '\n') { payload = i + 2u; found = 1; break; }
        if (data[i] == '\r' && data[i + 1] == '\n' && i + 3u < length &&
            data[i + 2] == '\r' && data[i + 3] == '\n') {
            payload = i + 4u; found = 1; break;
        }
    }
    if (!found || payload > MAX_HEADER) return 0;

    header_length = payload < sizeof(header) ? payload : sizeof(header) - 1u;
    for (uint32_t i = 0; i < header_length; i++) header[i] = (char)data[i];
    header[header_length] = 0;

    int version = 0;
    if (text_equal_n(header, "NXPKG1", 6)) version = 1;
    else if (text_equal_n(header, "NXPKG2", 6)) version = 2;
    else return 0;

    char size_text[16], hash_text[16];
    if (!header_value(header, "name", package->entry.name, sizeof(package->entry.name)) ||
        !header_value(header, "version", package->entry.version, sizeof(package->entry.version)) ||
        !header_value(header, "arch", package->entry.arch, sizeof(package->entry.arch)) ||
        !header_value(header, "summary", package->entry.summary, sizeof(package->entry.summary)) ||
        !header_value(header, "size", size_text, sizeof(size_text)) ||
        !header_value(header, "fnv1a32", hash_text, sizeof(hash_text)))
        return 0;

    package->entry.size = decimal_value(size_text, text_length(size_text));
    package->entry.hash = hex_value(hash_text, text_length(hash_text));
    package->payload_offset = payload;
    package->payload_length = length - payload;
    package->file_count = 0;

    if (version == 1) {
        char mode_text[8];
        if (!header_value(header, "target", package->files[0].target,
                          sizeof(package->files[0].target)) ||
            !header_value(header, "mode", mode_text, sizeof(mode_text)))
            return 0;
        package->files[0].mode = parse_mode_text(mode_text);
        if (!package->files[0].mode) package->files[0].mode = 0755u;
        package->files[0].size = package->entry.size;
        package->files[0].hash = package->entry.hash;
        package->files[0].offset = 0;
        package->file_count = 1;
        return 1;
    }

    char files_text[16];
    if (!header_value(header, "files", files_text, sizeof(files_text))) return 0;
    uint32_t expected = decimal_value(files_text, text_length(files_text));
    if (!expected || expected > PKG_MAX_FILES) return 0;

    uint32_t count = 0;
    const char* line = header;
    while (*line) {
        const char* end = line;
        while (*end && *end != '\n') end++;
        uint32_t line_length = (uint32_t)(end - line);
        if (line_length && line[line_length - 1] == '\r') line_length--;
        if (line_length > 5 && text_equal_n(line, "file=", 5)) {
            if (count >= expected) return 0;
            if (!parse_file_line(line + 5, line_length - 5, &package->files[count]))
                return 0;
            count++;
        }
        line = *end ? end + 1 : end;
    }
    if (count != expected) return 0;

    uint32_t position = 0;
    for (uint32_t i = 0; i < count; i++) {
        pkg_file_t* file = &package->files[i];
        if (file->offset != position) return 0;
        if (file->size > package->entry.size ||
            file->offset > package->entry.size - file->size) return 0;
        position += file->size;
    }
    if (position != package->entry.size) return 0;
    package->file_count = count;
    return 1;
}

static int header_contains(const uint8_t* data, uint32_t length,
                           const char* needle) {
    uint32_t n = text_length(needle);
    for (uint32_t i = 0; i + n <= length; i++) {
        uint32_t j = 0;
        while (j < n && lower((char)data[i + j]) == needle[j]) j++;
        if (j == n) return 1;
    }
    return 0;
}

static int parse_content_length(const uint8_t* data, uint32_t length,
                                uint32_t* result) {
    const char* key = "content-length:";
    uint32_t key_length = text_length(key);
    for (uint32_t i = 0; i + key_length <= length; i++) {
        uint32_t j = 0;
        while (j < key_length && lower((char)data[i + j]) == key[j]) j++;
        if (j != key_length) continue;
        uint32_t value = i + key_length;
        while (value < length && (data[value] == ' ' || data[value] == '\t')) value++;
        uint32_t n = 0, number = 0;
        while (value + n < length && data[value + n] >= '0' && data[value + n] <= '9') {
            number = number * 10u + (uint32_t)(data[value + n] - '0');
            n++;
        }
        if (n) { *result = number; return 1; }
    }
    return 0;
}

static int http_get(const char* path, uint8_t* buffer, uint32_t capacity,
                    uint32_t* body_length) {
    uint32_t server_ip = 0;
    int32_t resolver = sys_dns_start(REPO_HOST);
    if (resolver < 0) {
        print("pkg: DNS lookup failed\n");
        return 0;
    }
    uint32_t dns_iterations = 0;
    int32_t dns_result = 0;
    while (!dns_result) {
        sys_yield();
        dns_result = sys_dns_poll((uint32_t)resolver, &server_ip);
        if (++dns_iterations > 1000000u) {
            print("pkg: DNS lookup timed out\n");
            return 0;
        }
    }
    if (dns_result != 1) {
        print("pkg: DNS lookup failed\n");
        return 0;
    }

    int32_t handle = sys_tcp_connect(server_ip, HTTP_PORT);
    if (handle < 0) {
        print("pkg: cannot connect to " REPO_HOST "\n");
        return 0;
    }

    uint32_t start_tick = sys_get_ticks();
    uint32_t iterations = 0;
    int32_t state = USER_TCP_SYN_SENT;
    while (state != USER_TCP_ESTABLISHED) {
        sys_yield();
        state = sys_tcp_state((uint32_t)handle);
        if (state < 0 || state == USER_TCP_CLOSED ||
            (uint32_t)(sys_get_ticks() - start_tick) > 2000u ||
            ++iterations > 1000000u) {
            sys_tcp_close((uint32_t)handle);
            print("pkg: connection timed out\n");
            return 0;
        }
    }

    char request[320];
    uint32_t request_length = 0;
    const char* parts[] = {
        "GET ", path, " HTTP/1.1\r\nHost: " REPO_HOST
        "\r\nUser-Agent: nixpkg/" PKG_VERSION " (NixelOS)"
        "\r\nAccept: */*\r\nConnection: close\r\n\r\n"
    };
    for (uint32_t p = 0; p < sizeof(parts) / sizeof(parts[0]); p++) {
        const char* source = parts[p];
        while (*source) {
            if (request_length + 1u >= sizeof(request)) {
                sys_tcp_close((uint32_t)handle);
                print("pkg: request too long\n");
                return 0;
            }
            request[request_length++] = *source++;
        }
    }
    if (!sys_tcp_send((uint32_t)handle, request, request_length)) {
        sys_tcp_close((uint32_t)handle);
        print("pkg: send failed\n");
        return 0;
    }

    uint32_t received_total = 0;
    uint32_t body_offset = 0;
    int overflow = 0;
    uint8_t chunk[2048];
    start_tick = sys_get_ticks();
    iterations = 0;
    for (;;) {
        sys_yield();
        int32_t received = sys_tcp_read((uint32_t)handle, chunk, sizeof(chunk));
        if (received < 0) {
            sys_tcp_close((uint32_t)handle);
            print("pkg: receive failed\n");
            return 0;
        }
        if ((uint32_t)received > capacity - received_total) {
            overflow = 1;
        } else {
            for (int32_t i = 0; i < received; i++)
                buffer[received_total + (uint32_t)i] = chunk[i];
            received_total += (uint32_t)received;
        }
        if (!body_offset) {
            for (uint32_t i = 0; i + 1u < received_total; i++) {
                if (buffer[i] == '\r' && i + 3u < received_total &&
                    buffer[i + 1] == '\n' && buffer[i + 2] == '\r' &&
                    buffer[i + 3] == '\n') { body_offset = i + 4u; break; }
                if (buffer[i] == '\n' && buffer[i + 1] == '\n') {
                    body_offset = i + 2u; break;
                }
            }
        }

        state = sys_tcp_state((uint32_t)handle);
        if (state < 0 || ((state == USER_TCP_CLOSE_WAIT ||
                           state == USER_TCP_CLOSED) && received == 0)) break;
        if ((uint32_t)(sys_get_ticks() - start_tick) > 4000u ||
            ++iterations > 4000000u) {
            sys_tcp_close((uint32_t)handle);
            print("pkg: download timed out\n");
            return 0;
        }
    }
    sys_tcp_close((uint32_t)handle);

    if (overflow) {
        print("pkg: response is larger than the client buffer\n");
        return 0;
    }
    if (!body_offset || received_total < body_offset) {
        print("pkg: malformed HTTP response\n");
        return 0;
    }
    if (!(received_total > 4 && buffer[0] == 'H' && buffer[1] == 'T' &&
          buffer[2] == 'T' && buffer[3] == 'P') ||
        !(buffer[9] == '2' && buffer[10] == '0' && buffer[11] == '0')) {
        print("pkg: server returned an error\n");
        return 0;
    }
    if (header_contains(buffer, body_offset, "transfer-encoding:") &&
        header_contains(buffer, body_offset, "chunked")) {
        print("pkg: server used chunked encoding (unsupported)\n");
        return 0;
    }

    uint32_t length = received_total - body_offset;
    uint32_t declared = 0;
    if (parse_content_length(buffer, body_offset, &declared) && declared < length)
        length = declared;
    for (uint32_t i = 0; i < length; i++)
        buffer[i] = buffer[body_offset + i];
    *body_length = length;
    return 1;
}

static int ensure_directories(void) {
    sys_fs_mkdir(LOCAL_DIR);
    sys_fs_mkdir(CACHE_DIR);
    return 1;
}

static int load_index(char* buffer, uint32_t capacity, uint32_t* length) {
    int32_t size = sys_fs_read(LOCAL_INDEX, 0, 0);
    if (size < 0) return 0;
    if ((uint32_t)size > capacity) {
        print("pkg: local index is too large\n");
        return 0;
    }
    int32_t result = sys_fs_read(LOCAL_INDEX, buffer, capacity);
    if (result < 0) return 0;
    *length = (uint32_t)result;
    return 1;
}

static int load_db(char* buffer, uint32_t capacity, uint32_t* length) {
    int32_t result = sys_fs_read(LOCAL_DB, buffer, capacity);
    if (result < 0) { *length = 0; return 1; }
    *length = (uint32_t)result;
    return 1;
}

static int db_rewrite(const char* name, const char* record) {
    uint32_t length = 0;
    load_db(dbbuf, sizeof(dbbuf), &length);
    uint32_t out = 0;
    uint32_t pos = 0;
    while (pos < length) {
        uint32_t start = pos, end;
        pos = next_line(dbbuf, length, pos, &end);
        if (end == start) continue;
        char line_name[33];
        if (!split_field(dbbuf + start, end - start, 0, line_name, sizeof(line_name)))
            continue;
        if (text_equal(line_name, name)) continue;
        if (out + (end - start) + 1u >= sizeof(outbuf)) break;
        for (uint32_t i = 0; i < end - start; i++) outbuf[out++] = dbbuf[start + i];
        outbuf[out++] = '\n';
    }
    if (record) {
        uint32_t record_length = text_length(record);
        if (out + record_length + 1u >= sizeof(outbuf)) {
            print("pkg: installed database is full\n");
            return 0;
        }
        for (uint32_t i = 0; i < record_length; i++) outbuf[out++] = record[i];
        outbuf[out++] = '\n';
    }
    if (sys_fs_write(LOCAL_DB, outbuf, out) != (int32_t)out) {
        print("pkg: cannot write the installed database\n");
        return 0;
    }
    return 1;
}

static int db_find(const char* name, char* version, uint32_t version_capacity,
                   char* target, uint32_t target_capacity) {
    uint32_t length = 0;
    load_db(dbbuf, sizeof(dbbuf), &length);
    uint32_t pos = 0;
    while (pos < length) {
        uint32_t start = pos, end;
        pos = next_line(dbbuf, length, pos, &end);
        if (end == start) continue;
        char line_name[33];
        if (!split_field(dbbuf + start, end - start, 0, line_name, sizeof(line_name)))
            continue;
        if (!text_equal(line_name, name)) continue;
        split_field(dbbuf + start, end - start, 1, version, version_capacity);
        split_field(dbbuf + start, end - start, 2, target, target_capacity);
        return 1;
    }
    return 0;
}

static int db_list(void) {
    uint32_t length = 0;
    load_db(dbbuf, sizeof(dbbuf), &length);
    if (!length) { print("No packages are installed.\n"); return 1; }
    print_padded("NAME", 20);
    print_padded("VERSION", 12);
    print("TARGET\n");
    uint32_t pos = 0;
    while (pos < length) {
        uint32_t start = pos, end;
        pos = next_line(dbbuf, length, pos, &end);
        if (end == start) continue;
        char name[33], version[20], target[128];
        if (!split_field(dbbuf + start, end - start, 0, name, sizeof(name))) continue;
        split_field(dbbuf + start, end - start, 1, version, sizeof(version));
        split_field(dbbuf + start, end - start, 2, target, sizeof(target));
        print_padded(name, 20);
        print_padded(version, 12);
        print(target);
        char extra_field[128];
        uint32_t extra = 0;
        while (split_field(dbbuf + start, end - start, 3 + extra,
                           extra_field, sizeof(extra_field))) extra++;
        if (extra) {
            print(" (+");
            print_u32(extra);
            print(" more)");
        }
        print("\n");
    }
    return 1;
}

static int valid_target(const char* target) {
    if (target[0] != '/') return 0;
    uint32_t length = text_length(target);
    if (length < 6 || length >= 128) return 0;
    if (target[length - 1] == '/') return 0;
    for (uint32_t i = 0; i + 1u < length; i++) {
        if (target[i] == '.' && target[i + 1] == '.') return 0;
        if (target[i] == '|') return 0;
    }
    return 1;
}

static void ensure_parents(const char* path) {
    char directory[128];
    uint32_t length = text_length(path);
    for (uint32_t i = 1; i < length; i++) {
        if (path[i] != '/') continue;
        if (i >= sizeof(directory)) return;
        for (uint32_t j = 0; j < i; j++) directory[j] = path[j];
        directory[i] = 0;
        sys_fs_mkdir(directory);
    }
}

static int install_entry(const pkg_entry_t* expected) {
    char url[192];
    copy_text(url, sizeof(url), PKG_REPO_BASE "/");
    uint32_t used = text_length(url);
    uint32_t path_length = text_length(expected->path);
    if (used + path_length + 1u >= sizeof(url)) {
        print("pkg: repository path is too long\n");
        return 0;
    }
    for (uint32_t i = 0; i < path_length; i++) url[used + i] = expected->path[i];
    url[used + path_length] = 0;

    if (!expected->size || expected->size > MAX_PACKAGE_BYTES) {
        print("pkg: package is too large\n");
        return 0;
    }
    uint32_t need = expected->size + MAX_HEADER + MAX_HTTP_HEADER;
    if (need < expected->size) {
        print("pkg: package is too large\n");
        return 0;
    }

    uint8_t* buffer = netbuf;
    uint32_t capacity = sizeof(netbuf);
    int dynamic = 0;
    if (need > capacity) {
        buffer = sys_memory_alloc(need);
        if (!buffer) {
            print("pkg: not enough memory for the package\n");
            return 0;
        }
        capacity = need;
        dynamic = 1;
    }

    uint32_t length = 0;
    int result = 0;
    if (!http_get(url, buffer, capacity, &length)) goto done;

    pkg_package_t package;
    if (!parse_package(buffer, length, &package)) {
        print("pkg: package is malformed\n");
        goto done;
    }
    if (!text_equal(package.entry.name, expected->name) ||
        !text_equal(package.entry.version, expected->version) ||
        !text_equal(package.entry.arch, expected->arch)) {
        print("pkg: package metadata does not match the index\n");
        goto done;
    }
    if (package.payload_length != package.entry.size ||
        package.entry.size != expected->size ||
        package.entry.hash != expected->hash) {
        print("pkg: package size mismatch\n");
        goto done;
    }
    if (fnv1a(buffer + package.payload_offset, package.payload_length) != package.entry.hash) {
        print("pkg: package checksum mismatch\n");
        goto done;
    }

    for (uint32_t i = 0; i < package.file_count; i++) {
        pkg_file_t* file = &package.files[i];
        if (!valid_target(file->target)) {
            print("pkg: package has an invalid target path\n");
            goto done;
        }
        if (file->size > MAX_FILE_BYTES ||
            file->offset > package.payload_length ||
            file->size > package.payload_length - file->offset) {
            print("pkg: package file is too large or malformed\n");
            goto done;
        }
        if (fnv1a(buffer + package.payload_offset + file->offset, file->size) != file->hash) {
            print("pkg: package file checksum mismatch\n");
            goto done;
        }
    }

    print("Installing ");
    print(package.entry.name);
    print(" ");
    print(package.entry.version);
    print("\n");

    for (uint32_t i = 0; i < package.file_count; i++) {
        pkg_file_t* file = &package.files[i];
        ensure_parents(file->target);
        print("  ");
        print(file->target);
        print("\n");
        int32_t written = sys_fs_write(file->target,
            buffer + package.payload_offset + file->offset, file->size);
        if (written != (int32_t)file->size) {
            print("pkg: write failed (run 'sudo pkg install ");
            print(package.entry.name);
            print("')\n");
            goto done;
        }
        sys_fs_chmod(file->target, file->mode);
    }

    char record[4096];
    uint32_t out = 0;
    const char* name = package.entry.name;
    const char* version = package.entry.version;
    while (*name && out + 2u < sizeof(record)) record[out++] = *name++;
    if (out + 2u < sizeof(record)) record[out++] = '|';
    while (*version && out + 2u < sizeof(record)) record[out++] = *version++;
    for (uint32_t i = 0; i < package.file_count; i++) {
        if (out + 2u < sizeof(record)) record[out++] = '|';
        const char* target = package.files[i].target;
        while (*target && out + 2u < sizeof(record)) record[out++] = *target++;
    }
    record[out] = 0;
    if (!db_rewrite(package.entry.name, record)) goto done;

    print("Installed ");
    print(package.entry.name);
    print(" (");
    print_u32(package.entry.size);
    print(" bytes, checksum ");
    print_hash(package.entry.hash);
    print(")\n");
    result = 1;

done:
    if (dynamic) sys_memory_free(buffer);
    return result;
}

static int cmd_update(void) {
    ensure_directories();
    uint32_t length = 0;
    if (!http_get(INDEX_REMOTE, netbuf, sizeof(netbuf), &length)) return 0;
    if (length < 7 || !text_equal_n((const char*)netbuf, "NXIDX1", 6)) {
        print("pkg: repository index has an unexpected format\n");
        return 0;
    }
    if (length > MAX_INDEX) {
        print("pkg: repository index is too large\n");
        return 0;
    }
    if (sys_fs_write(LOCAL_INDEX, netbuf, length) != (int32_t)length) {
        print("pkg: cannot write " LOCAL_INDEX "\n");
        return 0;
    }

    sys_fs_chmod(LOCAL_INDEX, 0666);
    print("Updated package index: ");
    print_u32(index_count((const char*)netbuf, length, PKG_ARCH));
    print(" " PKG_ARCH " packages, ");
    print_u32(length);
    print(" bytes.\n");
    return 1;
}

static int cmd_list(int search, const char* term) {
    uint32_t length = 0;
    if (!load_index(indexbuf, sizeof(indexbuf), &length)) {
        print("pkg: package index not found; run 'pkg update'\n");
        return 0;
    }
    uint32_t count = 0;
    uint32_t pos = 0;
    print_padded("NAME", 18);
    print_padded("VERSION", 10);
    print_padded("ARCH", 6);
    print_padded("SUMMARY", 44);
    print("\n");
    while (pos < length) {
        uint32_t start = pos, end;
        pos = next_line(indexbuf, length, pos, &end);
        if (end == start) continue;
        if (end - start >= 6 && text_equal_n(indexbuf + start, "NXIDX1", 6)) continue;
        pkg_entry_t entry;
        if (!parse_index_line(indexbuf + start, end - start, &entry)) continue;
        if (!text_equal(entry.arch, PKG_ARCH)) continue;
        if (search) {
            char display[140];
            uint32_t out = 0;
            for (uint32_t i = 0; entry.name[i] && out + 2u < sizeof(display); i++)
                display[out++] = entry.name[i];
            display[out++] = ' ';
            for (uint32_t i = 0; entry.summary[i] && out + 2u < sizeof(display); i++)
                display[out++] = entry.summary[i];
            if (!contains_ci(display, out, term)) continue;
        }
        print_padded(entry.name, 18);
        print_padded(entry.version, 10);
        print_padded(entry.arch, 6);
        print_padded(entry.summary, 44);
        print("\n");
        count++;
    }
    if (!count) {
        if (search) print("No matching packages.\n");
        else print("The repository is empty.\n");
    }
    return 1;
}

static int cmd_info(const char* name) {
    uint32_t length = 0;
    if (!load_index(indexbuf, sizeof(indexbuf), &length)) {
        print("pkg: package index not found; run 'pkg update'\n");
        return 0;
    }
    pkg_entry_t entry;
    if (!index_find(indexbuf, length, name, PKG_ARCH, &entry)) {
        if (index_find(indexbuf, length, name, 0, &entry)) {
            print("pkg: ");
            print(name);
            print(" is available for ");
            print(entry.arch);
            print(", not " PKG_ARCH "\n");
        } else {
            print("pkg: package not found: ");
            print(name);
            print("\n");
        }
        return 0;
    }
    print("Name:     "); print(entry.name); print("\n");
    print("Version:  "); print(entry.version); print("\n");
    print("Arch:     "); print(entry.arch); print("\n");
    print("Size:     "); print_u32(entry.size); print(" bytes\n");
    print("Checksum: "); print_hash(entry.hash); print("\n");
    print("Summary:  "); print(entry.summary); print("\n");
    print("File:     "); print(entry.path); print("\n");
    char version[20], target[128];
    if (db_find(entry.name, version, sizeof(version), target, sizeof(target))) {
        print("Installed: yes (");
        print(version);
        print(")\n");
        uint32_t db_length = 0;
        load_db(dbbuf, sizeof(dbbuf), &db_length);
        uint32_t pos = 0;
        while (pos < db_length) {
            uint32_t start = pos, end;
            pos = next_line(dbbuf, db_length, pos, &end);
            if (end == start) continue;
            char line_name[33];
            if (!split_field(dbbuf + start, end - start, 0, line_name, sizeof(line_name)))
                continue;
            if (!text_equal(line_name, entry.name)) continue;
            for (uint32_t field = 2;
                 split_field(dbbuf + start, end - start, field, target, sizeof(target));
                 field++) {
                print("  ");
                print(target);
                print("\n");
            }
            break;
        }
    } else {
        print("Installed: no\n");
    }
    return 1;
}

static int cmd_install(const char* name) {
    uint32_t length = 0;
    if (!load_index(indexbuf, sizeof(indexbuf), &length)) {
        print("pkg: package index not found; run 'pkg update'\n");
        return 0;
    }
    pkg_entry_t entry;
    if (!index_find(indexbuf, length, name, PKG_ARCH, &entry)) {
        if (index_find(indexbuf, length, name, 0, &entry)) {
            print("pkg: ");
            print(name);
            print(" is available for ");
            print(entry.arch);
            print(", not " PKG_ARCH "\n");
        } else {
            print("pkg: package not found: ");
            print(name);
            print("\nRun 'pkg search <term>' to look for one.\n");
        }
        return 0;
    }
    ensure_directories();
    return install_entry(&entry);
}

static int cmd_remove(const char* name) {
    uint32_t length = 0;
    load_db(dbbuf, sizeof(dbbuf), &length);
    uint32_t pos = 0;
    int found = 0;
    char version[20], target[128];
    while (pos < length) {
        uint32_t start = pos, end;
        pos = next_line(dbbuf, length, pos, &end);
        if (end == start) continue;
        char line_name[33];
        if (!split_field(dbbuf + start, end - start, 0, line_name, sizeof(line_name)))
            continue;
        if (!text_equal(line_name, name)) continue;
        found = 1;
        split_field(dbbuf + start, end - start, 1, version, sizeof(version));
        for (uint32_t field = 2;
             split_field(dbbuf + start, end - start, field, target, sizeof(target));
             field++) {
            if (!valid_target(target)) {
                print("pkg: installed record has an invalid target\n");
                return 0;
            }
            print("Removing ");
            print(name);
            print(" ");
            print(version);
            print(" (");
            print(target);
            print(")\n");
            if (sys_fs_delete(target) < 0) {
                print("pkg: cannot delete ");
                print(target);
                print(" (run 'sudo pkg remove ");
                print(name);
                print("')\n");
                return 0;
            }
        }
    }
    if (!found) {
        print("pkg: package is not installed: ");
        print(name);
        print("\n");
        return 0;
    }
    if (!db_rewrite(name, 0)) return 0;
    print("Removed ");
    print(name);
    print("\n");
    return 1;
}

static int cmd_upgrade(void) {
    uint32_t index_length = 0;
    if (!load_index(indexbuf, sizeof(indexbuf), &index_length)) {
        print("pkg: package index not found; run 'pkg update'\n");
        return 0;
    }
    uint32_t db_length = 0;
    load_db(dbbuf, sizeof(dbbuf), &db_length);

    char names[MAX_INSTALLED][33];
    char versions[MAX_INSTALLED][20];
    uint32_t installed = 0;
    uint32_t pos = 0;
    while (pos < db_length && installed < MAX_INSTALLED) {
        uint32_t start = pos, end;
        pos = next_line(dbbuf, db_length, pos, &end);
        if (end == start) continue;
        if (!split_field(dbbuf + start, end - start, 0, names[installed],
                         sizeof(names[installed]))) continue;
        split_field(dbbuf + start, end - start, 1, versions[installed],
                    sizeof(versions[installed]));
        installed++;
    }

    uint32_t upgraded = 0;
    for (uint32_t i = 0; i < installed; i++) {
        pkg_entry_t entry;
        if (!index_find(indexbuf, index_length, names[i], PKG_ARCH, &entry)) continue;
        if (!version_newer(entry.version, versions[i])) continue;
        print(names[i]);
        print(": ");
        print(versions[i]);
        print(" -> ");
        print(entry.version);
        print("\n");
        if (install_entry(&entry)) upgraded++;
    }
    if (!upgraded) print("Everything is up to date.\n");
    else {
        print("Upgraded ");
        print_u32(upgraded);
        print(" package(s).\n");
    }
    return 1;
}

static void usage(void) {
    print("nixpkg " PKG_VERSION " - NixelOS package manager\n"
          "Repository: http://" REPO_HOST PKG_REPO_BASE "\n"
          "Architecture: " PKG_ARCH "\n\n"
          "Usage: pkg <command> [arguments]\n"
          "  update             Download the package index\n"
          "  list               List available packages\n"
          "  search <term>      Search names and summaries\n"
          "  info <name>        Show details for one package\n"
          "  install <name>     Download and install (root for /usr/bin)\n"
          "  remove <name>      Uninstall a package (root)\n"
          "  installed          List installed packages\n"
          "  upgrade            Install newer versions of installed packages\n"
          "  version            Show the client version\n");
}

void user_main(const char* arguments) {
    const char* source = arguments ? arguments : "";
    uint32_t copied = 0;
    while (source[copied] && copied + 1u < sizeof(argument_copy)) {
        argument_copy[copied] = source[copied];
        copied++;
    }
    argument_copy[copied] = 0;
    const char* args = argument_copy;
    while (*args == ' ') args++;
    if (!*args) { usage(); return; }

    char command[24];
    uint32_t length = 0;
    while (args[length] && args[length] != ' ' && length + 1u < sizeof(command)) {
        command[length] = args[length];
        length++;
    }
    command[length] = 0;
    while (args[length] == ' ') length++;
    const char* rest = args + length;

    if (text_equal(command, "help") || text_equal(command, "--help") ||
        text_equal(command, "-h")) {
        usage();
    } else if (text_equal(command, "update")) {
        cmd_update();
    } else if (text_equal(command, "list")) {
        cmd_list(0, 0);
    } else if (text_equal(command, "search")) {
        if (!*rest) print("Usage: pkg search <term>\n");
        else cmd_list(1, rest);
    } else if (text_equal(command, "info")) {
        if (!*rest) print("Usage: pkg info <name>\n");
        else cmd_info(rest);
    } else if (text_equal(command, "install")) {
        if (!*rest) print("Usage: pkg install <name>\n");
        else cmd_install(rest);
    } else if (text_equal(command, "remove") || text_equal(command, "uninstall")) {
        if (!*rest) print("Usage: pkg remove <name>\n");
        else cmd_remove(rest);
    } else if (text_equal(command, "installed")) {
        db_list();
    } else if (text_equal(command, "upgrade")) {
        cmd_upgrade();
    } else if (text_equal(command, "version") || text_equal(command, "--version")) {
        print("nixpkg " PKG_VERSION "\n");
    } else {
        print("pkg: unknown command '");
        print(command);
        print("'\n\n");
        usage();
    }
}
