#ifndef NIXEL_BOARD_GOYAVE_I2C_H
#define NIXEL_BOARD_GOYAVE_I2C_H

#include "types.h"

void goyave_i2c_init(void);
int goyave_i2c_write(uint8_t addr, const uint8_t *data, int length);
int goyave_i2c_read(uint8_t addr, uint8_t *data, int length);
int goyave_i2c_reg_read(uint8_t addr, uint16_t reg, uint8_t *data, int length);
int goyave_i2c_last_error(void);
uint32_t goyave_i2c_ctl(void);
uint32_t goyave_i2c_cmd(void);

#endif
