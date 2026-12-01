#ifndef NIXEL_BOARD_GOYAVE_ADI_H
#define NIXEL_BOARD_GOYAVE_ADI_H

#include "types.h"

uint16_t goyave_adi_read(uint32_t phys);
void goyave_adi_write(uint32_t phys, uint16_t value);
void goyave_adi_init(void);
void goyave_touch_power_on(void);

#endif
