#ifndef ARCH_ARM_MMU_H
#define ARCH_ARM_MMU_H

#include "types.h"

void arm_mmu_init(void);
uint32_t arm_mmu_sctlr(void);
uint32_t arm_user_heap_alloc(uint32_t bytes);
int arm_user_heap_free(uint32_t address);

#endif
