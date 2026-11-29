#include "types.h"
#include "virtio_net.h"
#include "hal/net.h"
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
static uint8_t initialized;

const pci_device_t* sys_net_pci_device(void) { return 0; }

void sys_net_get_device_info(uint16_t* vendor_out, uint16_t* device_out,
                             const char** name_out) {
    if (vendor_out) *vendor_out = 0x1AF4;
    if (device_out) *device_out = 0x1000;
    if (name_out) *name_out = "virtio-net";
}

uint8_t sys_net_init(uint16_t io) {
    (void)io;
    initialized = (uint8_t)(virtio_net_init() != 0);
    return initialized;
}

uint8_t sys_net_is_ready(void) { return initialized; }

void sys_net_shutdown(void) { initialized = 0; }

void sys_net_poll(void) {
    if (!initialized) return;
    uint8_t frame[1600];
    int length;
    while ((length = virtio_net_receive(frame, sizeof(frame))) > 0) {
        if (primary_receiver) primary_receiver(frame, (uint32_t)length);
        if (ethernet_receiver && ethernet_receiver != primary_receiver)
            ethernet_receiver(frame, (uint32_t)length);
    }
    ipv4_poll();
    tcp_poll();
}

void sys_net_wait(void) { task_sleep_ms(2); }

uint8_t sys_net_send(const uint8_t* data, uint32_t length) {
    return (uint8_t)(virtio_net_send(data, length) != 0);
}

void sys_net_set_receive_handler(net_receive_handler_t handler) {
    primary_receiver = handler;
}

uint64_t sys_net_get_mac_address(void) { return virtio_net_mac(); }

void sys_net_set_ip_address(uint32_t address) { local_ip = address; }

uint32_t sys_net_get_ip_address(void) { return local_ip; }

void sys_net_get_diagnostics(net_diagnostics_t* diagnostics) {
    if (!diagnostics) return;
    for (uint32_t i = 0; i < sizeof(*diagnostics); i++)
        ((uint8_t*)diagnostics)[i] = 0;
    diagnostics->initialized = initialized;
    diagnostics->init_failure = initialized ? NET_INIT_FAILURE_NONE : NET_INIT_FAILURE_DISCOVERY;
}

uint8_t sys_net_link_is_ready(sys_net_link_t link) {
    return link == SYS_NET_ETHERNET ? initialized : 0;
}

uint8_t sys_net_link_send(sys_net_link_t link, const uint8_t* data, uint32_t length) {
    if (link != SYS_NET_ETHERNET) return 0;
    return sys_net_send(data, length);
}

void sys_net_link_set_receive_handler(sys_net_link_t link, net_receive_handler_t handler) {
    if (link == SYS_NET_ETHERNET) ethernet_receiver = handler;
}

uint64_t sys_net_link_mac(sys_net_link_t link) {
    return link == SYS_NET_ETHERNET ? virtio_net_mac() : 0;
}

uint32_t sys_net_link_ip(sys_net_link_t link) {
    return link == SYS_NET_ETHERNET ? local_ip : 0;
}

uint8_t sys_net_select_wifi(void) { return 0; }
void sys_net_wifi_down(void) { }

void sys_net_initialize_stack(void) {
    uint64_t mac = virtio_net_mac();
    uint8_t address[6];
    for (int i = 5; i >= 0; i--) {
        address[i] = (uint8_t)mac;
        mac >>= 8;
    }
    ipv4_init(0, address, 0, 0);
    arp_init(0, address);
    icmp_init();
    udp_init();
    tcp_init();
}

void sys_net_configure_address(void) {
    dhcp_lease_t lease;
    if (!dhcp_request(&lease, 4)) {
        debug_print("[DHCP] No lease; configure an address in Settings\n");
    } else {
        debug_print("[DHCP] Lease acquired: ");
        debug_hex(lease.address);
        debug_print("\n");
    }
}

void sys_net_get_configuration(uint32_t* subnet_mask, uint32_t* gateway,
                               uint8_t* dhcp_leased) {
    ipv4_get_configuration(subnet_mask, gateway);
    if (dhcp_leased) *dhcp_leased = dhcp_get_lease()->leased;
}

uint8_t sys_net_set_manual_configuration(uint32_t address, uint32_t mask,
                                         uint32_t gateway) {
    uint32_t host = ~mask;
    if (!initialized || !address || (address >> 24) == 0 ||
        (address >> 24) == 127 || (address >> 24) >= 224 || !mask ||
        (host & (host + 1)) || host < 3 || !(address & host) ||
        (address & host) == host ||
        (gateway && ((gateway & mask) != (address & mask) ||
         !(gateway & host) || (gateway & host) == host || gateway == address)))
        return 0;
    dhcp_clear_lease();
    ipv4_set_configuration(address, gateway, mask);
    return 1;
}

void net_rx_signal(void) { }
void net_rx_backlog(void) { }
