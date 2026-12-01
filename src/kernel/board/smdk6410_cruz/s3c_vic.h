#ifndef BOARD_SMDK6410_S3C_VIC_H
#define BOARD_SMDK6410_S3C_VIC_H

#include "types.h"

#define S3C_TIMER4_IRQ  28u
#define S3C_UART1_IRQ   38u
#define S3C_VIC_MAX_IRQ 64u

int      s3c_vic_init(void);
void     s3c_vic_enable(uint32_t irq);
void     s3c_vic_disable(uint32_t irq);
uint32_t s3c_vic_ack(void);
void     s3c_vic_eoi(uint32_t irq);

#endif
