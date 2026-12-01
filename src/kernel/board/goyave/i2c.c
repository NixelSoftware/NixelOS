#include "i2c.h"

#define I2C_BASE 0xF536C000u

#define I2C_CTL   0x00u
#define I2C_CMD   0x04u
#define I2C_CLKD0 0x08u
#define I2C_CLKD1 0x0Cu
#define I2C_RST   0x10u

#define CTL_INT_ACK  (1u << 0)
#define CTL_EN       (1u << 4)

#define CMD_INT_ACK  (1u << 0)
#define CMD_TX_ACK   (1u << 1)
#define CMD_WRITE    (1u << 2)
#define CMD_READ     (1u << 3)
#define CMD_STOP     (1u << 4)
#define CMD_START    (1u << 5)
#define CMD_ACK      (1u << 6)

#define AON_APB_EB0 (*(volatile uint32_t *)0xF5250000u)
#define AON_APB_RST0 (*(volatile uint32_t *)0xF5250008u)
#define AP_APB_GATE (*(volatile uint32_t *)0xF53B0000u)
#define AON_CLK_I2C (*(volatile uint32_t *)0xF5242058u)
#define AP_CLK_I2C1 (*(volatile uint32_t *)0xF53A007Cu)

static int last_error;

static inline uint32_t rd(uint32_t offset)
{
    return *(volatile uint32_t *)(I2C_BASE + offset);
}

static inline void wr(uint32_t offset, uint32_t value)
{
    *(volatile uint32_t *)(I2C_BASE + offset) = value;
}

static int wait_done(void)
{
    int i;

    for (i = 0; i < 20000; i++) {
        if (rd(I2C_CTL) & CTL_INT_ACK) {
            break;
        }
    }
    if ((rd(I2C_CTL) & CTL_INT_ACK) == 0) {
        last_error = -1;
        return -1;
    }

    wr(I2C_CMD, (rd(I2C_CMD) & 0xFF00u) | CMD_INT_ACK);

    for (i = 0; i < 20000; i++) {
        if ((rd(I2C_CMD) & CMD_ACK) == 0) {
            return 0;
        }
    }
    last_error = -2;
    return -1;
}

void goyave_i2c_init(void)
{
    int i;

    AON_APB_EB0 |= (1u << 26) | (1u << 31);
    AP_APB_GATE |= (1u << 18) | (1u << 9);

    for (i = 0; i < 1000; i++) {
        __asm__ volatile("");
    }

    AON_CLK_I2C = (AON_CLK_I2C & ~0x3u) | 0x1u;
    AP_CLK_I2C1 = (AP_CLK_I2C1 & ~0x703u) | 0x1u;

    for (i = 0; i < 1000; i++) {
        __asm__ volatile("");
    }

    AON_APB_RST0 |= (1u << 30);
    AON_APB_RST0 &= ~(1u << 30);

    wr(I2C_CTL, 0);
    wr(I2C_CLKD0, 64);
    wr(I2C_CLKD1, 0);
    wr(I2C_RST, 1);
    wr(I2C_RST, 0);
    wr(I2C_CMD, CMD_INT_ACK);
    wr(I2C_CTL, CTL_EN | (1u << 3));

    last_error = 0;
}

int goyave_i2c_write(uint8_t addr, const uint8_t *data, int length)
{
    int i;

    wr(I2C_CMD, ((uint32_t)((addr & 0x7Fu) << 1) << 8) | CMD_START | CMD_WRITE);
    if (wait_done() != 0) {
        return -1;
    }

    for (i = 0; i < length; i++) {
        uint32_t cmd = ((uint32_t)data[i] << 8) | CMD_WRITE;
        if (i == length - 1) {
            cmd |= CMD_STOP;
        }
        wr(I2C_CMD, cmd);
        if (wait_done() != 0) {
            return -1;
        }
    }
    return 0;
}

int goyave_i2c_read(uint8_t addr, uint8_t *data, int length)
{
    int i;

    wr(I2C_CMD, ((uint32_t)(((addr & 0x7Fu) << 1) | 1u) << 8) |
                CMD_START | CMD_WRITE);
    if (wait_done() != 0) {
        return -1;
    }

    for (i = 0; i < length; i++) {
        uint32_t cmd = CMD_READ;
        if (i == length - 1) {
            cmd |= CMD_STOP | CMD_TX_ACK;
        }
        wr(I2C_CMD, cmd);
        if (wait_done() != 0) {
            return -1;
        }
        data[i] = (uint8_t)(rd(I2C_CMD) >> 8);
    }
    return 0;
}

int goyave_i2c_reg_read(uint8_t addr, uint16_t reg, uint8_t *data, int length)
{
    uint8_t index[2];
    int i;

    index[0] = (uint8_t)(reg & 0xFFu);
    index[1] = (uint8_t)(reg >> 8);

    if (goyave_i2c_write(addr, index, 2) != 0) {
        return -1;
    }

    for (i = 0; i < 1000; i++) {
        __asm__ volatile("");
    }

    return goyave_i2c_read(addr, data, length);
}

int goyave_i2c_last_error(void)
{
    return last_error;
}

uint32_t goyave_i2c_ctl(void)
{
    return rd(I2C_CTL);
}

uint32_t goyave_i2c_cmd(void)
{
    return rd(I2C_CMD);
}
