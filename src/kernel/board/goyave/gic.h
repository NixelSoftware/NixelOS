#ifndef NIXEL_BOARD_GOYAVE_GIC_H
#define NIXEL_BOARD_GOYAVE_GIC_H

#include "types.h"

void goyave_gic_init(void);
uint32_t goyave_gic_ack(void);
void goyave_gic_eoi(uint32_t iar);
uint32_t goyave_gicd_read(uint32_t offset);
uint32_t goyave_gicc_read(uint32_t offset);

#endif
