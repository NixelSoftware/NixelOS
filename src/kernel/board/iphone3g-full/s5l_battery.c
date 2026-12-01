#include "types.h"
#include "s5l_battery.h"
#include "s5l_i2c.h"
#include "arch/arch.h"

#define PMU_WRITE_ADDRESS 0xE6u
#define PMU_READ_ADDRESS  0xE7u

#define PMU_ADCC3 0x52u
#define PMU_ADCC2 0x53u
#define PMU_ADCC1 0x54u
#define PMU_ADCS1 0x55u
#define PMU_ADCS3 0x57u

#define PMU_ADCC1_START  0x01u
#define PMU_ADCC1_ADC_AV_16 (0x3u << 2)

static int cached_percent;
static uint8_t have_reading;
static uint8_t bus_ready;

static void delay_us(uint32_t microseconds) {
    uint64_t start = arch_timer_ticks();
    uint64_t wait = (uint64_t)microseconds * 1000u;

    while (arch_timer_ticks() - start < wait)
        ;
}

static int pmu_write(uint8_t reg, uint8_t value) {
    uint8_t buffer[2] = {reg, value};
    return s5l_i2c_write(PMU_WRITE_ADDRESS, buffer, sizeof(buffer));
}

static int pmu_read(uint8_t reg, uint8_t* out) {
    return s5l_i2c_read(PMU_READ_ADDRESS, reg, out, 1);
}

int s5l_battery_millivolts(void) {
    if (!bus_ready) {
        s5l_i2c_init();
        bus_ready = 1;
    }

    if (pmu_write(PMU_ADCC3, 0) < 0)
        return -1;
    if (pmu_write(PMU_ADCC3, 0) < 0)
        return -1;
    delay_us(30);
    if (pmu_write(PMU_ADCC2, 0) < 0)
        return -1;
    if (pmu_write(PMU_ADCC1, PMU_ADCC1_START | PMU_ADCC1_ADC_AV_16) < 0)
        return -1;

    delay_us(30000);

    uint8_t lower;
    if (pmu_read(PMU_ADCS3, &lower) < 0)
        return -1;
    if ((lower & 0x80u) == 0)
        return -1;

    uint8_t upper;
    if (pmu_read(PMU_ADCS1, &upper) < 0)
        return -1;

    uint32_t raw = ((uint32_t)upper << 2) | (lower & 0x3u);
    return (int)(raw * 6000u / 1023u);
}

static int percent_from_millivolts(int millivolts) {
    static const int voltages[] = {4200, 4100, 4000, 3900, 3800, 3700, 3600, 3500, 3400};
    static const int percents[] = {100, 95, 85, 72, 58, 42, 26, 12, 0};
    const int count = (int)(sizeof(voltages) / sizeof(voltages[0]));

    if (millivolts >= voltages[0])
        return 100;
    if (millivolts <= voltages[count - 1])
        return 0;

    for (int i = 0; i < count - 1; i++) {
        if (millivolts <= voltages[i] && millivolts >= voltages[i + 1]) {
            int span = voltages[i] - voltages[i + 1];
            int offset = millivolts - voltages[i + 1];
            int percent = percents[i + 1] +
                          (percents[i] - percents[i + 1]) * offset / span;
            return percent;
        }
    }

    return 0;
}

void s5l_battery_refresh(void) {
    int millivolts = s5l_battery_millivolts();
    cached_percent = millivolts < 0 ? -1 : percent_from_millivolts(millivolts);
    have_reading = 1;
}

int s5l_battery_percent(void) {
    return have_reading ? cached_percent : -1;
}
