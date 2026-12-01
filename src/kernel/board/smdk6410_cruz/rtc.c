#include "types.h"
#include "drivers/rtc.h"

static uint64_t epoch;

uint64_t rtc_get_epoch(void) {
    return epoch;
}

void rtc_set_epoch(uint64_t seconds) {
    epoch = seconds;
}

static void epoch_to_time(uint64_t seconds, rtc_time_t* out) {
    uint32_t days = (uint32_t)(seconds / 86400u);
    uint32_t remainder = (uint32_t)(seconds % 86400u);
    out->hour = (uint8_t)(remainder / 3600u);
    out->minute = (uint8_t)((remainder / 60u) % 60u);
    out->second = (uint8_t)(remainder % 60u);
    int32_t z = (int32_t)days + 719468;
    int32_t era = (z >= 0 ? z : z - 146096) / 146097;
    uint32_t doe = (uint32_t)(z - era * 146097);
    uint32_t yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    int32_t year = (int32_t)yoe + era * 400;
    uint32_t doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    uint32_t mp = (5u * doy + 2u) / 153u;
    uint32_t day = doy - (153u * mp + 2u) / 5u + 1u;
    uint32_t month = mp + (mp < 10u ? 3u : (uint32_t)-9);
    year += (month <= 2u);
    out->year = (uint16_t)year;
    out->month = (uint8_t)month;
    out->day = (uint8_t)day;
}

void rtc_get_time(rtc_time_t* out) {
    if (!out)
        return;
    epoch_to_time(rtc_get_epoch(), out);
}

void rtc_format_time_hm(char out[6]) {
    rtc_time_t now;
    rtc_get_time(&now);
    out[0] = (char)('0' + now.hour / 10);
    out[1] = (char)('0' + now.hour % 10);
    out[2] = ':';
    out[3] = (char)('0' + now.minute / 10);
    out[4] = (char)('0' + now.minute % 10);
    out[5] = 0;
}
