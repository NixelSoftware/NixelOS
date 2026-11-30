#ifndef KERNEL_USB_EHCI_H
#define KERNEL_USB_EHCI_H
#include "../../hal/usb.h"
#include "uhci.h"
#include "../../hal/usb_report.h"
void ehci_report(usb_text_t* t);
#define EHCI_MAX_CONTROLLERS 2u
#define EHCI_PORTS_PER_CONTROLLER 15u
#define EHCI_ROOT_PORT_COUNT (EHCI_MAX_CONTROLLERS * EHCI_PORTS_PER_CONTROLLER)
#define EHCI_ADDRESS_BASE 32u
const usb_hci_ops_t* ehci_get_ops(void);
int ehci_controller_owned(uint8_t bus,uint8_t slot,uint8_t function);
int ehci_storage_info(unsigned port,uint8_t* addr,uint8_t* iface,uint8_t* in,uint8_t* out);
int ehci_storage_clear_halt(uint8_t addr,uint8_t ep,int in);
int ehci_storage_reset(uint8_t addr,uint8_t iface,uint8_t in,uint8_t out);

/* Control transfer to an enumerated device; returns bytes moved or -1. */
int ehci_control(uint8_t address,usb_device_request_t* request,void* data);
/* One isochronous IN stream at a time. The sink receives each transaction's
 * payload from ehci_iso_service(), or a null pointer after a transfer error.
 * max_packet is the endpoint's raw wMaxPacketSize. */
typedef void (*ehci_iso_sink_t)(const uint8_t* data,uint32_t length);
int ehci_iso_start(uint8_t address,uint8_t ep,uint16_t max_packet,ehci_iso_sink_t sink);
void ehci_iso_stop(void);
void ehci_iso_service(void);
#endif
