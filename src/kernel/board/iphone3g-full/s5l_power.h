#ifndef BOARD_IPHONE3G_S5L_POWER_H
#define BOARD_IPHONE3G_S5L_POWER_H

#include "types.h"

void s5l_power_init(void);
void s5l_power_poll(void);
int s5l_home_button_pressed(void);
int s5l_volume_up_pressed(void);
__attribute__((noreturn)) void s5l_power_reboot(void);

#endif
