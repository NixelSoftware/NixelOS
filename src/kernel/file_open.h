#ifndef KERNEL_FILE_OPEN_H
#define KERNEL_FILE_OPEN_H

#include "types.h"
#include "fs.h"

uint32_t file_open_start(const char* directory, const char* filter, uint32_t owner);
int file_open_info(uint32_t token, char* directory, uint32_t directory_capacity,
                   char* filter, uint32_t filter_capacity);
int file_open_result(uint32_t token, const char* path);
int file_open_poll(uint32_t token, uint32_t owner, char* path, uint32_t capacity);
int file_open_cancel(uint32_t token, uint32_t owner);
void file_open_forget_owner(uint32_t owner);

#endif
