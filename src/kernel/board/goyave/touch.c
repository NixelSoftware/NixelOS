#include "touch.h"
#include "i2c.h"

#define TOUCH_ADDR 0x20u

#define AON_APB_EB0 (*(volatile uint32_t *)0xF5250000u)
#define GPIO_BASE   0xF5220000u
#define TOUCH_GPIO  82u

static volatile uint32_t *gpio_group(void)
{
    return (volatile uint32_t *)(GPIO_BASE + 0x80u * (TOUCH_GPIO >> 4));
}

void goyave_touch_init(void)
{
    volatile uint32_t *group = gpio_group();
    uint32_t bit = 1u << (TOUCH_GPIO & 15u);

    AON_APB_EB0 |= (1u << 3);

    group[0x04 / 4] |= bit;
    group[0x08 / 4] &= ~bit;
    group[0x28 / 4] |= bit;
}

uint32_t goyave_touch_irq_level(void)
{
    volatile uint32_t *group = gpio_group();
    uint32_t bit = 1u << (TOUCH_GPIO & 15u);
    return (group[0x00 / 4] & bit) ? 1u : 0u;
}

int goyave_touch_read_id(uint16_t *hw, uint16_t *fw)
{
    uint8_t data[2];

    if (goyave_i2c_reg_read(TOUCH_ADDR, 0x0014, data, 2) != 0) {
        return -1;
    }
    *hw = (uint16_t)(data[0] | (data[1] << 8));

    if (goyave_i2c_reg_read(TOUCH_ADDR, 0x0012, data, 2) != 0) {
        return -1;
    }
    *fw = (uint16_t)(data[0] | (data[1] << 8));
    return 0;
}

int goyave_touch_read(goyave_touch_point_t *point)
{
    uint8_t data[34];

    if (goyave_i2c_reg_read(TOUCH_ADDR, 0x0080, data, sizeof(data)) != 0) {
        return -1;
    }

    point->status = (uint32_t)data[0] | ((uint32_t)data[1] << 8);
    point->fingers = data[2];
    point->x = (uint32_t)data[4] | ((uint32_t)data[5] << 8);
    point->y = (uint32_t)data[6] | ((uint32_t)data[7] << 8);
    point->pressure = data[8];
    return 0;
}
