#include "types.h"
#include "s5l_touch.h"
#include "s5l_lcd.h"
#include "arch/arch.h"
#include "s5l_timer.h"
#include "../../../system/services/input/input.h"

#define SPI1_BASE 0x3CE00000u
#define SPI_CONTROL  0x00u
#define SPI_SETUP    0x04u
#define SPI_STATUS   0x08u
#define SPI_TXDATA   0x10u
#define SPI_RXDATA   0x20u
#define SPI_CLKDIV   0x30u
#define SPI_CNT      0x34u

#define SPI_REG(offset) (*(volatile uint32_t*)(SPI1_BASE + (offset)))

#define GPIO_FSEL 0x3E400320u
#define SPI_CS_PIN 0x1800u

#define GPIOIC_BASE 0x39A00000u
#define GPIOIC_INTSTAT(group) (0x0A0u + 4u * (group))
#define GPIOIC_INTEN(group)   (0x0C0u + 4u * (group))
#define ATN_GROUP 4u
#define ATN_BIT   27u

#define CLOCK_GATES 0x3C50004Cu
#define SPI1_GATE_BIT 11u

#define SENSOR_WIDTH  4602u
#define SENSOR_HEIGHT 7306u

#define PACKET_MAX 1024u


typedef struct {
    uint8_t type;
    uint8_t frame_num;
    uint8_t header_len;
    uint8_t unk_3;
    uint32_t timestamp;
    uint8_t unk_8;
    uint8_t unk_9;
    uint8_t unk_a;
    uint8_t unk_b;
    uint16_t unk_c;
    uint16_t is_image;
    uint8_t num_fingers;
    uint8_t finger_data_len;
    uint16_t unk_12;
    uint16_t unk_14;
    uint16_t unk_16;
} mt_frame_header_t;

typedef struct {
    uint8_t id;
    uint8_t event;
    uint8_t unk_2;
    uint8_t unk_3;
    int16_t x;
    int16_t y;
    int16_t vel_x;
    int16_t vel_y;
    uint16_t radius2;
    uint16_t radius3;
    uint16_t angle;
    uint16_t radius1;
    uint16_t contact_density;
    uint16_t unk_16;
    uint16_t unk_18;
    uint16_t unk_1a;
} finger_data_t;

static uint8_t tx_packet[PACKET_MAX];
static uint8_t rx_packet[PACKET_MAX];
static uint8_t read_packet[PACKET_MAX];
static int cur_nop = 1;
static int flip_nop = 1;
static int32_t last_x;
static int32_t last_y;
static inline void spi_write(uint32_t offset, uint32_t value);
static inline uint32_t spi_read(uint32_t offset);

static inline void spi_write(uint32_t offset, uint32_t value) {
    SPI_REG(offset) = value;
}

static inline uint32_t spi_read(uint32_t offset) {
    return SPI_REG(offset);
}

static void cs_level(uint32_t level) {
    *(volatile uint32_t*)GPIO_FSEL = (SPI_CS_PIN << 8) | 0xEu | (level & 1u);
}

static void delay_us(uint32_t microseconds) {
    uint64_t start = arch_timer_ticks();
    uint64_t wait = (uint64_t)microseconds * 1000u;
    while (arch_timer_ticks() - start < wait)
        ;
}

static void spi_transfer(const uint8_t* tx, int tx_len, uint8_t* rx, int rx_len) {
    int tx_done = 0;
    int rx_done = 0;

    cs_level(0);
    delay_us(5000);

    uint32_t control = spi_read(SPI_CONTROL);
    spi_write(SPI_CONTROL, control | (1u << 2) | (1u << 3));

    uint32_t status = spi_read(SPI_STATUS);
    while ((status >> 8) & 0xFu) {
        (void)spi_read(SPI_RXDATA);
        status = spi_read(SPI_STATUS);
    }
    spi_write(SPI_STATUS, status);

    int preload = tx_len > 8 ? 8 : tx_len;
    for (int i = 0; i < preload; i++)
        spi_write(SPI_TXDATA, tx[tx_done++]);

    spi_write(SPI_CNT, (uint32_t)rx_len);
    spi_write(SPI_CONTROL, 1);

    uint64_t start = arch_timer_ticks();
    for (;;) {
        if (arch_timer_ticks() - start > 500000000ull)
            break;

        uint32_t current = spi_read(SPI_STATUS);
        if (current & (1u << 1)) {
            if (tx_done < tx_len) {
                int can_tx = 8 - (int)((current >> 4) & 0xFu);
                while (can_tx-- > 0 && tx_done < tx_len) {
                    spi_write(SPI_TXDATA, tx[tx_done++]);
                }
            }

            int can_rx = (int)((current >> 8) & 0xFu);
            while (can_rx-- > 0 && rx_done < rx_len) {
                rx[rx_done++] = (uint8_t)spi_read(SPI_RXDATA);
            }
        } else if (current & (1u << 0)) {
            int can_rx = (int)((current >> 8) & 0xFu);
            while (can_rx-- > 0 && rx_done < rx_len) {
                rx[rx_done++] = (uint8_t)spi_read(SPI_RXDATA);
            }
        }

        spi_write(SPI_STATUS, current);

        if (tx_done >= tx_len && rx_done >= rx_len &&
            ((spi_read(SPI_STATUS) >> 4) & 0xFu) == 0)
            break;
    }

    while (rx_done < rx_len)
        rx[rx_done++] = (uint8_t)spi_read(SPI_RXDATA);

    spi_write(SPI_STATUS, spi_read(SPI_STATUS));
    cs_level(1);
}

static int read_frame_length(int* length) {
    for (unsigned i = 0; i < sizeof(tx_packet); i++)
        tx_packet[i] = 0;

    tx_packet[0] = flip_nop ? 0xEB : 0xEA;
    tx_packet[1] = (uint8_t)cur_nop;
    tx_packet[2] = 0;

    uint32_t checksum = 0;
    for (unsigned i = 0; i < 14; i++)
        checksum += tx_packet[i];
    tx_packet[14] = checksum & 0xFFu;
    tx_packet[15] = (checksum >> 8) & 0xFFu;

    spi_transfer(tx_packet, 16, rx_packet, 16);

    checksum = 0;
    for (unsigned i = 0; i < 14; i++)
        checksum += rx_packet[i];

    if (((uint32_t)rx_packet[14] | ((uint32_t)rx_packet[15] << 8)) != checksum) {
        delay_us(1000);
        return 0;
    }

    *length = rx_packet[1] | (rx_packet[2] << 8);
    return 1;
}

static volatile uint32_t render_frames;
static volatile uint32_t timer_ticks;
static volatile uint32_t touch_good;
static volatile uint32_t touch_bad;

void s5l_debug_frames(uint32_t frames) {
    render_frames = frames;
}

static int append_number(char* out, uint32_t value, int max_digits) {
    char digits[10];
    int count = 0;

    do {
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value && count < max_digits);

    for (int i = count - 1; i >= 0; i--)
        *out++ = digits[i];
    return count;
}

static void draw_debug_counters(void) {
    char text[32];
    char* position = text;

    *position++ = 'F';
    *position++ = ':';
    position += append_number(position, render_frames, 8);
    *position++ = ' ';
    *position++ = 'T';
    *position++ = ':';
    position += append_number(position, timer_ticks, 8);
    *position = 0;

    int length = (int)(position - text);
    int width = (int)s5l_lcd_width();
    int x = (width - length * 8) / 2;

    s5l_lcd_rect(x - 2, 2, length * 8 + 4, 12, 0x0000u);
    s5l_lcd_text(x, 4, text, 0xFFFFu, 0x0000u, 1);

    char second[32];
    char* position2 = second;
    *position2++ = 'S';
    *position2++ = ':';
    position2 += append_number(position2, touch_good, 8);
    *position2++ = ' ';
    *position2++ = 'E';
    *position2++ = ':';
    position2 += append_number(position2, touch_bad, 8);
    *position2 = 0;

    int length2 = (int)(position2 - second);
    int x2 = (width - length2 * 8) / 2;
    s5l_lcd_rect(x2 - 2, 14, length2 * 8 + 4, 10, 0x0000u);
    s5l_lcd_text(x2, 15, second, 0xFFFFu, 0x0000u, 1);
}

void s5l_debug_heartbeat(uint32_t ticks) {
    timer_ticks = ticks;
    if ((ticks % 10u) == 0)
        draw_debug_counters();
}

static void draw_touch_marker(int32_t x, int32_t y) {
    int x0 = x - 5;
    int y0 = y - 5;

    s5l_lcd_rect(x0, y0, 10, 1, 0xF800u);
    s5l_lcd_rect(x0, y0 + 9, 10, 1, 0xF800u);
    s5l_lcd_rect(x0, y0, 1, 10, 0xF800u);
    s5l_lcd_rect(x0 + 9, y0, 1, 10, 0xF800u);
    s5l_lcd_rect(x - 1, y - 1, 2, 2, 0xFFFFu);
}

static void enqueue_touch(int32_t x, int32_t y, uint32_t buttons) {
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x >= screen_width) x = screen_width - 1;
    if (y >= screen_height) y = screen_height - 1;

    os_input_event_t event = {0};
    event.type = OS_INPUT_MOUSE_ABS;
    event.mouse_x = x;
    event.mouse_y = y;
    event.mouse_buttons = buttons;
    input_enqueue_event(&event);
    draw_touch_marker(x, y);
    last_x = x;
    last_y = y;
}

static void handle_packet(const uint8_t* data, int length) {
    if (length < (int)sizeof(mt_frame_header_t))
        return;

    const mt_frame_header_t* header = (const mt_frame_header_t*)data;
    if (header->header_len < 18)
        return;
    if (header->header_len > length)
        return;

    if (header->num_fingers == 0) {
        enqueue_touch(last_x, last_y, 0);
        return;
    }

    int offset = header->header_len;
    if (header->finger_data_len < sizeof(finger_data_t))
        return;
    if (offset + (int)sizeof(finger_data_t) > length)
        return;

    const finger_data_t* finger = (const finger_data_t*)(data + offset);
    int32_t x = (finger->x * (int32_t)screen_width) / (int32_t)SENSOR_WIDTH;
    int32_t y = ((int32_t)SENSOR_HEIGHT - finger->y) * (int32_t)screen_height /
                (int32_t)SENSOR_HEIGHT;
    uint32_t buttons = (finger->event == 3u || finger->event == 4u) ? 1u : 0u;
    enqueue_touch(x, y, buttons);
}

static int read_result_data(int length) {
    if (length > (int)PACKET_MAX)
        length = (int)PACKET_MAX;

    for (unsigned i = 0; i < PACKET_MAX; i++)
        read_packet[i] = 0;

    read_packet[0] = flip_nop ? 0xEB : 0xEA;
    read_packet[1] = (uint8_t)cur_nop;
    read_packet[2] = 1;

    uint32_t checksum = 0;
    for (unsigned i = 0; i < 14; i++)
        checksum += read_packet[i];
    read_packet[length - 2] = checksum & 0xFFu;
    read_packet[length - 1] = (checksum >> 8) & 0xFFu;

    spi_transfer(read_packet, length, rx_packet, length);

    if (rx_packet[0] != 0xEA && !(flip_nop && rx_packet[0] == 0xEB)) {
        delay_us(1000);
        return 0;
    }

    checksum = 0;
    for (unsigned i = 0; i < 5; i++)
        checksum += rx_packet[i];
    if ((checksum & 0xFFu) != 0) {
        delay_us(1000);
        return 0;
    }

    int packet_len = rx_packet[2] | (rx_packet[3] << 8);
    if (packet_len <= 2)
        return 1;

    checksum = 0;
    for (int i = 5; i < 5 + packet_len - 2; i++)
        checksum += rx_packet[i];

    if (((uint32_t)rx_packet[length - 2] | ((uint32_t)rx_packet[length - 1] << 8)) != checksum) {
        delay_us(1000);
        return 0;
    }

    handle_packet(rx_packet + 5, packet_len - 2);
    return 1;
}

static int read_frame(void) {
    int length = 0;

    if (!read_frame_length(&length)) {
        if (flip_nop)
            cur_nop = cur_nop == 1 ? 2 : 1;
        return 0;
    }

    if (length)
        read_result_data(length + 5);

    if (flip_nop)
        cur_nop = cur_nop == 1 ? 2 : 1;
    return 1;
}

void s5l_touch_init(void) {
    volatile uint32_t* stat = (volatile uint32_t*)(GPIOIC_BASE + GPIOIC_INTSTAT(ATN_GROUP));
    volatile uint32_t* enable = (volatile uint32_t*)(GPIOIC_BASE + GPIOIC_INTEN(ATN_GROUP));

    *(volatile uint32_t*)CLOCK_GATES &= ~(1u << SPI1_GATE_BIT);
    spi_write(SPI_CONTROL, 1);

    *stat = 1u << ATN_BIT;
    *enable |= 1u << ATN_BIT;
    cur_nop = 1;
    flip_nop = 1;
    last_x = screen_width / 2;
    last_y = screen_height / 2;
    cs_level(1);
}

void s5l_touch_reset(void) {
    cur_nop = 1;
    flip_nop = 1;
    s5l_touch_init();
}


void s5l_touch_poll(void) {
    volatile uint32_t* stat = (volatile uint32_t*)(GPIOIC_BASE + GPIOIC_INTSTAT(ATN_GROUP));

    for (int frame = 0; frame < 8; frame++) {
        if (!(*stat & (1u << ATN_BIT)))
            break;
        *stat = 1u << ATN_BIT;
        if (read_frame())
            touch_good++;
        else
            touch_bad++;
    }
}
