#ifndef BOARD_IPHONE3G_S5L_I2C_H
#define BOARD_IPHONE3G_S5L_I2C_H

#include "types.h"

void s5l_i2c_init(void);
int  s5l_i2c_write(uint8_t address, const uint8_t* data, int length);
int  s5l_i2c_read(uint8_t address, uint8_t reg, uint8_t* out, int length);

#endif
