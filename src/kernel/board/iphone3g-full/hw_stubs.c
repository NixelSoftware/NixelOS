#include "types.h"
#include <stddef.h>
#include "arch/arch.h"
#include "task.h"
#include "s5l_power.h"
#include "drivers/acpi.h"
#include "drivers/nvme.h"
#include "drivers/ahci.h"
#include "drivers/floppy.h"
#include "drivers/power.h"
#include "drivers/rtc.h"
#include "drivers/delay.h"
#include "drivers/usb/ehci.h"
#include "drivers/usb/uhci.h"
#include "hal/net.h"
#include "hal/wifi.h"
#include "net/ipv4.h"
#include "net/icmp.h"
#include "net/dns.h"
#include "net/ntp.h"
#include "net/tcp.h"
#include "drivers/pci.h"
#include "drivers/serial.h"
#include "s5l_sdio.h"
#include "../../../system/graphics/dialog/crash_dialog.h"

user_crash_info_t last_user_crash;

int acpi_init(void) { return 0; }
uint8_t acpi_rtc_century_register(void) { return 0; }
int nvme_init(void) { return 0; }
void ahci_init(void) { }
int ata_is_atapi(unsigned drive) { (void)drive; return 0; }

int floppy_init(void) { return 0; }
int floppy_read_sectors(uint32_t lba, uint8_t count, uint8_t* buffer) {
    (void)lba; (void)count; (void)buffer;
    return 0;
}
int floppy_write_sectors(uint32_t lba, uint8_t count, const uint8_t* buffer) {
    (void)lba; (void)count; (void)buffer;
    return 0;
}

void power_shutdown(void) { arch_halt_forever(); }
void power_reboot(void) { s5l_power_reboot(); }

void usb_hal_init(void) { }
void usb_hal_register(const usb_hci_ops_t* driver) { (void)driver; }
void usb_poll(void) { }
const usb_hci_ops_t* ehci_get_ops(void) { return 0; }
const usb_hci_ops_t* uhci_get_ops(void) { return 0; }

void b44_set_init_progress(void (*progress)(const char* status)) { (void)progress; }
void r8169_set_init_progress(void (*progress)(const char* status)) { (void)progress; }

void driver_delay_us(uint32_t microseconds) {
    volatile uint32_t count = microseconds * 200u;
    while (count--) arch_cpu_relax();
}

uint32_t pci_device_count(void) { return 0; }
const pci_device_t* pci_device_at(uint32_t index) { (void)index; return 0; }

static s5l_sdio_info_t sdio_info;
static int sdio_probed;
static char wifi_status_text[128] = "Wi-Fi: SDIO probe disabled\n";

static char* text_append(char* out, const char* text) {
    while (*text)
        *out++ = *text++;
    return out;
}

static char* text_hex(char* out, uint32_t value, int digits) {
    static const char hex[] = "0123456789abcdef";
    for (int shift = (digits - 1) * 4; shift >= 0; shift -= 4)
        *out++ = hex[(value >> shift) & 0xFu];
    return out;
}

void sys_wifi_probe(void) {
    if (sdio_probed)
        return;
    sdio_probed = 1;

    char* out = wifi_status_text;

    if (s5l_sdio_probe(&sdio_info)) {
        out = text_append(out, "Wi-Fi: SDIO card not responding\n");
    } else if (sdio_info.firmware == 0xFEDCu) {
        out = text_append(out, "Wi-Fi: 88W8686 firmware running, ioport 0x");
        out = text_hex(out, sdio_info.ioport, 6);
        out = text_append(out, "\n");
    } else {
        out = text_append(out, "Wi-Fi: 88W8686 detected, firmware not loaded (0x");
        out = text_hex(out, sdio_info.firmware, 4);
        out = text_append(out, ")\n");
    }

    *out = '\0';
    debug_print(wifi_status_text);
}

void sys_wifi_get_status(wifi_status_t* out) {
    if (out) for (uint32_t i = 0; i < sizeof(*out); i++) ((uint8_t*)out)[i] = 0;
}

const char* sys_wifi_status_text(void) { return wifi_status_text; }
unsigned sys_wifi_network_count(void) { return 0; }
int sys_wifi_get_network(unsigned index, il_network_t* out) {
    (void)index; (void)out;
    return 0;
}
const char* sys_wifi_scan(void) { return "No Wi-Fi adapter\n"; }
const char* sys_wifi_connect(unsigned network, const uint8_t* password, unsigned length) {
    (void)network; (void)password; (void)length;
    return "No Wi-Fi adapter\n";
}
void sys_wifi_disconnect(void) { }
int sys_wifi_is_connected(void) { return 0; }
void sys_wifi_poll(void) { }

const char* b43_probe_description(b43_probe_state_t state) {
    (void)state;
    return "unsupported";
}

const char* iwlegacy_description(iwlegacy_state_t state) {
    (void)state;
    return "unsupported";
}
void* wifi_crypto_memcpy(void* out, const void* in, size_t length) {
    uint8_t* d = out;
    const uint8_t* s = in;
    while (length--) *d++ = *s++;
    return out;
}

void* wifi_crypto_memmove(void* out, const void* in, size_t length) {
    uint8_t* d = out;
    const uint8_t* s = in;
    if ((unsigned long)d < (unsigned long)s) return wifi_crypto_memcpy(out, in, length);
    while (length) {
        length--;
        d[length] = s[length];
    }
    return out;
}

void* wifi_crypto_memset(void* out, int value, size_t length) {
    uint8_t* d = out;
    while (length--) *d++ = (uint8_t)value;
    return out;
}

int wifi_crypto_memcmp(const void* a, const void* b, size_t length) {
    const uint8_t* x = a;
    const uint8_t* y = b;
    while (length--) {
        if (*x != *y) return *x - *y;
        x++;
        y++;
    }
    return 0;
}

size_t wifi_crypto_strlen(const char* text) {
    size_t n = 0;
    while (text[n]) n++;
    return n;
}

void wifi_crypto_zero(void* memory, size_t length) {
    volatile uint8_t* p = memory;
    while (length--) *p++ = 0;
}
