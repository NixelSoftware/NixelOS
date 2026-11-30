#include "usb.h"
#include "usb_report.h"
#ifndef NIXEL_ARM
#include "../drivers/pci.h"
#endif
#include "../drivers/usb/mass_storage.h"
#include "../drivers/usb/uvc.h"
#include "../drivers/serial.h"

static const usb_hci_ops_t* controllers[2];
static unsigned controller_count;
void usb_hal_init(void) { controller_count=0; }
void usb_hal_register(const usb_hci_ops_t* driver) {
    if (!driver || controller_count==2) return;
    debug_print("[USB HAL] Registering Controller: "); debug_print(driver->name); debug_print("\n");
    if (driver->init && driver->init()<0) {
        debug_print("[USB HAL] Controller initialization failed or unavailable.\n"); return;
    }
    controllers[controller_count++]=driver;
}
int32_t usb_submit_transfer(uint8_t addr,uint8_t ep,usb_transfer_type_t type,
                            usb_direction_t dir,void* buf,uint32_t len) {
    for (unsigned i=0;i<controller_count;i++) {
        const usb_hci_ops_t* d=controllers[i];
        if ((!d->owns_address || d->owns_address(addr)) && d->submit_transfer)
            return d->submit_transfer(addr,ep,type,dir,buf,len);
    }
    return USB_TRANSFER_ERROR;
}
void usb_poll(void) {
    for (unsigned i=0;i<controller_count;i++) if (controllers[i]->poll) controllers[i]->poll();
    uvc_poll();
    usb_msc_probe();
}
void usb_shutdown(void) {
    for (unsigned i=0;i<controller_count;i++) if (controllers[i]->shutdown) controllers[i]->shutdown();
}
int usb_storage_info(unsigned port,uint8_t* addr,uint8_t* iface,uint8_t* in,uint8_t* out) {
    return port<UHCI_ROOT_PORT_COUNT ? uhci_storage_info(port,addr,iface,in,out) :
        ehci_storage_info(port-UHCI_ROOT_PORT_COUNT,addr,iface,in,out);
}
int usb_storage_clear_halt(uint8_t addr,uint8_t ep,int in) {
    return addr<EHCI_ADDRESS_BASE ? uhci_storage_clear_halt(addr,ep,in) : ehci_storage_clear_halt(addr,ep,in);
}
int usb_storage_reset(uint8_t addr,uint8_t iface,uint8_t in,uint8_t out) {
    return addr<EHCI_ADDRESS_BASE ? uhci_storage_reset(addr,iface,in,out) : ehci_storage_reset(addr,iface,in,out);
}

static char events[3072];
usb_text_t usb_events={events,0,sizeof(events)};
void usb_text(usb_text_t* t,const char* s) {
    while (*s && t->length<t->capacity) t->data[t->length++]=*s++;
}
void usb_text_hex(usb_text_t* t,uint32_t value,unsigned digits) {
    char text[9];
    for (unsigned i=0;i<digits;i++) text[i]="0123456789abcdef"[(value>>(4*(digits-1-i)))&15];
    text[digits]=0;
    usb_text(t,text);
}
#ifndef NIXEL_ARM
uint32_t usb_report(char* out,uint32_t capacity) {
    usb_text_t t={out,0,capacity};
    usb_text(&t,"USB controllers on PCI:\n");
    for (unsigned i=0;i<pci_device_count();i++) {
        const pci_device_t* d=pci_device_at(i);
        if (d->class_code!=0x0c || d->subclass!=3) continue;
        usb_text(&t," "); usb_text_hex(&t,d->bus,2); usb_text(&t,":"); usb_text_hex(&t,d->slot,2);
        usb_text(&t,"."); usb_text_hex(&t,d->function,1);
        usb_text(&t," "); usb_text_hex(&t,d->vendor_id,4); usb_text(&t,":"); usb_text_hex(&t,d->device_id,4);
        usb_text(&t,d->prog_if==0x20 ? " EHCI\n" : d->prog_if==0 ? " UHCI\n" :
                 d->prog_if==0x10 ? " OHCI (no driver)\n" : d->prog_if==0x30 ? " xHCI (no driver)\n" : " other\n");
    }
    usb_text(&t,"Ports now (c=connected):\n");
    ehci_report(&t);
    uhci_report(&t);
    usb_text(&t,"Events:\n");
    for (uint32_t i=0;i<usb_events.length && t.length<t.capacity;i++) t.data[t.length++]=usb_events.data[i];
    return t.length;
}
#endif
