#ifndef KERNEL_HAL_USB_REPORT_H
#define KERNEL_HAL_USB_REPORT_H
#include "../types.h"

/* Text report for diagnosing USB on machines without a serial port. Drivers
 * append events as they happen; usb_report() adds the current port states.
 * Events that no longer fit are dropped, keeping the earliest ones. */
typedef struct { char* data; uint32_t length, capacity; } usb_text_t;
void usb_text(usb_text_t* t, const char* s);
void usb_text_hex(usb_text_t* t, uint32_t value, unsigned digits);

extern usb_text_t usb_events;
static inline void usb_note(const char* s) { usb_text(&usb_events,s); }
static inline void usb_note_hex(uint32_t value, unsigned digits) { usb_text_hex(&usb_events,value,digits); }

/* Returns the number of bytes written, without a terminating zero. */
uint32_t usb_report(char* out, uint32_t capacity);
#endif
