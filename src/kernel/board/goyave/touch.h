#ifndef NIXEL_BOARD_GOYAVE_TOUCH_H
#define NIXEL_BOARD_GOYAVE_TOUCH_H

#include "types.h"

typedef struct {
    uint32_t status;
    uint32_t fingers;
    uint32_t x;
    uint32_t y;
    uint32_t pressure;
} goyave_touch_point_t;

void goyave_touch_init(void);
int goyave_touch_read_id(uint16_t *hw, uint16_t *fw);
int goyave_touch_read(goyave_touch_point_t *point);
uint32_t goyave_touch_irq_level(void);

#endif
