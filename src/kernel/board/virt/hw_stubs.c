#include "types.h"
#include <stddef.h>
#include "arch/arch.h"
#include "task.h"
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
#include "hal/audio.h"
#include "hal/wifi.h"
#include "net/ipv4.h"
#include "net/icmp.h"
#include "net/dns.h"
#include "net/ntp.h"
#include "net/tcp.h"
#include "drivers/pci.h"
#include "../../../system/services/audio/mixer.h"
#include "../../../system/services/audio/system_sound.h"
#include "../../../system/graphics/dialog/crash_dialog.h"

user_crash_info_t last_user_crash;

int acpi_init(void) { return 0; }
uint8_t acpi_rtc_century_register(void) { return 0; }
int nvme_init(void) { return 0; }
void ahci_init(void) { }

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
void power_reboot(void) { arch_halt_forever(); }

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

void audio_hal_init(void) { }
void audio_hal_register(const audio_driver_ops_t* driver) { (void)driver; }
uint32_t audio_device_count(void) { return 0; }
const char* audio_device_name(uint32_t index) { (void)index; return "none"; }
uint32_t audio_device_selected(void) { return 0; }
int32_t audio_device_select(uint32_t index) { (void)index; return -1; }
uint32_t audio_get_volume(void) { return 0; }
void audio_set_volume(uint32_t volume) { (void)volume; }
int32_t audio_init(uint32_t sample_rate) { (void)sample_rate; return -1; }
int32_t audio_write(const void* data, uint32_t length) { (void)data; (void)length; return -1; }
int32_t audio_status(void) { return 0; }
int32_t audio_pending_frames(void) { return 0; }
int32_t audio_drain(void) { return 0; }
void audio_service(void) { }
int32_t audio_opl_init(void) { return -1; }
int32_t audio_opl_write(uint32_t reg, uint32_t value) { (void)reg; (void)value; return -1; }
void audio_opl_shutdown(void) { }
void audio_shutdown(void) { }
void audio_interrupt(uint8_t int_no) { (void)int_no; }

int32_t audio_mixer_opl(uint32_t owner, uint32_t reg, uint32_t value) {
    (void)owner; (void)reg; (void)value;
    return -1;
}
int32_t audio_mixer_open(uint32_t owner, const user_audio_format_t* format) {
    (void)owner; (void)format;
    return -1;
}
int32_t audio_mixer_write(uint32_t owner, const void* data, uint32_t length) {
    (void)owner; (void)data; (void)length;
    return -1;
}
int32_t audio_mixer_status(uint32_t owner) { (void)owner; return 0; }
int32_t audio_mixer_drain(uint32_t owner) { (void)owner; return 0; }
void audio_mixer_close(uint32_t owner) { (void)owner; }
void audio_mixer_service(void) { }
int32_t audio_mixer_device_select(uint32_t index) { (void)index; return -1; }

void system_sound_start(void) { }
void system_sound_error(void) { }
void system_sound_poll(void) { }

void sys_wifi_probe(void) { }
void sys_wifi_get_status(wifi_status_t* out) {
    if (out) for (uint32_t i = 0; i < sizeof(*out); i++) ((uint8_t*)out)[i] = 0;
}
const char* sys_wifi_status_text(void) { return "No Wi-Fi adapter\n"; }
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
