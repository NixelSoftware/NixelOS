#ifndef BOARD_SMDK6410_CRUZ_SERIAL_H
#define BOARD_SMDK6410_CRUZ_SERIAL_H

#include "types.h"

void s3c_serial_init(void);
void s3c_serial_putc(char c);
void s3c_serial_write(const char* text);

#endif
