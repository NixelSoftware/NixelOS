#include "file_open.h"
#include "../system/loader/app_loader.h"

#define FILE_OPEN_MAX 8u
#define FILE_OPEN_TOKEN_BASE 0x40000000u
#define FILE_OPEN_FILTER_MAX 16u

typedef struct {
    uint32_t token;
    uint32_t owner;
    uint8_t active;
    uint8_t state;
    char directory[FS_MAX_PATH];
    char filter[FILE_OPEN_FILTER_MAX];
    char path[FS_MAX_PATH];
} file_open_request_t;

static file_open_request_t file_open_requests[FILE_OPEN_MAX];
static uint32_t file_open_next_token = FILE_OPEN_TOKEN_BASE;

static void copy_string(char* out, const char* in, uint32_t capacity) {
    uint32_t i = 0;
    if (!capacity) return;
    if (in) while (in[i] && i + 1 < capacity) { out[i] = in[i]; i++; }
    out[i] = '\0';
}

static file_open_request_t* find_request(uint32_t token) {
    for (uint32_t i = 0; i < FILE_OPEN_MAX; i++)
        if (file_open_requests[i].active && file_open_requests[i].token == token)
            return &file_open_requests[i];
    return 0;
}

static uint32_t allocate_token(void) {
    if (file_open_next_token < FILE_OPEN_TOKEN_BASE)
        file_open_next_token = FILE_OPEN_TOKEN_BASE;
    uint32_t token = file_open_next_token++;
    if (!file_open_next_token) file_open_next_token = FILE_OPEN_TOKEN_BASE;
    return token;
}

uint32_t file_open_start(const char* directory, const char* filter, uint32_t owner) {
    file_open_request_t* request = 0;
    for (uint32_t i = 0; i < FILE_OPEN_MAX; i++)
        if (!file_open_requests[i].active) { request = &file_open_requests[i]; break; }
    if (!request) return 0;

    const char* start = directory && directory[0] ? directory : "/";
    if (!fs_is_directory(start)) start = "/";
    request->active = 1;
    request->state = 0;
    request->owner = owner;
    request->token = allocate_token();
    copy_string(request->directory, start, sizeof(request->directory));
    copy_string(request->filter, filter, sizeof(request->filter));
    request->path[0] = '\0';

    char arguments[32];
    const char* prefix = "--pick-open ";
    uint32_t length = 0;
    while (prefix[length]) { arguments[length] = prefix[length]; length++; }
    char digits[10];
    uint32_t count = 0;
    uint32_t value = request->token;
    do { digits[count++] = (char)('0' + value % 10u); value /= 10u; } while (value);
    while (count) arguments[length++] = digits[--count];
    arguments[length] = '\0';

    if (app_loader_launch_detached(kernel_get_api(), "/usr/bin/files.bin", arguments) < 0) {
        request->active = 0;
        return 0;
    }
    return request->token;
}

int file_open_info(uint32_t token, char* directory, uint32_t directory_capacity,
                   char* filter, uint32_t filter_capacity) {
    file_open_request_t* request = find_request(token);
    if (!request) return -1;
    if (directory && directory_capacity)
        copy_string(directory, request->directory, directory_capacity);
    if (filter && filter_capacity)
        copy_string(filter, request->filter, filter_capacity);
    return 0;
}

int file_open_result(uint32_t token, const char* path) {
    file_open_request_t* request = find_request(token);
    if (!request || request->state) return -1;
    if (path && path[0]) {
        copy_string(request->path, path, sizeof(request->path));
        request->state = 1;
    } else {
        request->path[0] = '\0';
        request->state = 2;
    }
    return 0;
}

int file_open_poll(uint32_t token, uint32_t owner, char* path, uint32_t capacity) {
    file_open_request_t* request = find_request(token);
    if (!request || request->owner != owner) return -1;
    if (!request->state) return 0;
    int result = request->state == 1 ? 1 : 2;
    if (result == 1 && path && capacity)
        copy_string(path, request->path, capacity);
    request->active = 0;
    return result;
}

int file_open_cancel(uint32_t token, uint32_t owner) {
    file_open_request_t* request = find_request(token);
    if (!request || request->owner != owner) return -1;
    request->active = 0;
    return 0;
}

void file_open_forget_owner(uint32_t owner) {
    for (uint32_t i = 0; i < FILE_OPEN_MAX; i++)
        if (file_open_requests[i].active && file_open_requests[i].owner == owner)
            file_open_requests[i].active = 0;
}
