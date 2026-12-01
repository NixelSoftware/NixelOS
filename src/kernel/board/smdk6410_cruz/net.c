#include "types.h"
#include "hal/net.h"
#include "hal/wifi.h"
#include "drivers/pci.h"
#include "net/ipv4.h"
#include "net/arp.h"
#include "net/udp.h"
#include "net/icmp.h"
#include "net/tcp.h"
#include "net/dhcp.h"
#include "drivers/serial.h"
#include "task.h"

uint32_t net_driver_type = 0xFFFFFFFFu;

static net_receive_handler_t primary_receiver;
static net_receive_handler_t ethernet_receiver;
static uint32_t local_ip;

const pci_device_t* sys_net_pci_device(void) { return 0; }

void sys_net_get_device_info(uint16_t* vendor_out, uint16_t* device_out,
                             const char** name_out) {
    if (vendor_out) *vendor_out = 0;
    if (device_out) *device_out = 0;
    if (name_out) *name_out = "none";
}

uint8_t sys_net_init(uint16_t io) {
    (void)io;
    return 0;
}

uint8_t sys_net_is_ready(void) { return 0; }

void sys_net_shutdown(void) { }

void sys_net_poll(void) {
    ipv4_poll();
    tcp_poll();
}

void sys_net_wait(void) { task_sleep_ms(2); }

uint8_t sys_net_send(const uint8_t* data, uint32_t length) {
    (void)data;
    (void)length;
    return 0;
}

void sys_net_set_receive_handler(net_receive_handler_t handler) {
    primary_receiver = handler;
}

uint64_t sys_net_get_mac_address(void) { return 0; }

void sys_net_set_ip_address(uint32_t address) { local_ip = address; }

uint32_t sys_net_get_ip_address(void) { return local_ip; }

void sys_net_get_diagnostics(net_diagnostics_t* diagnostics) {
    if (!diagnostics) return;
    for (uint32_t i = 0; i < sizeof(*diagnostics); i++)
        ((uint8_t*)diagnostics)[i] = 0;
    diagnostics->initialized = 0;
    diagnostics->init_failure = NET_INIT_FAILURE_DISCOVERY;
}

uint8_t sys_net_link_is_ready(sys_net_link_t link) {
    (void)link;
    return 0;
}

uint8_t sys_net_link_send(sys_net_link_t link, const uint8_t* data, uint32_t length) {
    (void)link;
    (void)data;
    (void)length;
    return 0;
}

void sys_net_link_set_receive_handler(sys_net_link_t link, net_receive_handler_t handler) {
    if (link == SYS_NET_ETHERNET)
        ethernet_receiver = handler;
}

uint64_t sys_net_link_mac(sys_net_link_t link) {
    (void)link;
    return 0;
}

uint32_t sys_net_link_ip(sys_net_link_t link) {
    (void)link;
    return 0;
}

uint8_t sys_net_select_wifi(void) { return 0; }
void sys_net_wifi_down(void) { }

void sys_net_initialize_stack(void) {
    uint8_t address[6] = {0, 0, 0, 0, 0, 0};
    ipv4_init(0, address, 0, 0);
    arp_init(0, address);
    icmp_init();
    udp_init();
    tcp_init();
}

void sys_net_configure_address(void) {
    debug_print("[NET] No network adapter\n");
}

void sys_net_get_configuration(uint32_t* subnet_mask, uint32_t* gateway,
                               uint8_t* dhcp_leased) {
    ipv4_get_configuration(subnet_mask, gateway);
    if (dhcp_leased) *dhcp_leased = 0;
}

uint8_t sys_net_set_manual_configuration(uint32_t address, uint32_t mask,
                                         uint32_t gateway) {
    (void)address;
    (void)mask;
    (void)gateway;
    return 0;
}

void net_rx_signal(void) { }
void net_rx_backlog(void) { }
