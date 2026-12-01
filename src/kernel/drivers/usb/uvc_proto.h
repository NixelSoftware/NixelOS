#ifndef USB_UVC_PROTO_H
#define USB_UVC_PROTO_H
#include "../../types.h"

/* Hardware-independent USB Video Class parsing: descriptors, payload
 * reassembly and YUY2 conversion. Only uncompressed YUY2 over isochronous
 * endpoints is supported. */
#define UVC_MAX_WIDTH 640u
#define UVC_MAX_HEIGHT 480u
#define UVC_MAX_FRAME_BYTES (UVC_MAX_WIDTH * UVC_MAX_HEIGHT * 2u)
#define UVC_MAX_ALTS 16u

typedef struct {
    uint8_t alternate, endpoint;
    uint16_t max_packet; /* Raw wMaxPacketSize: size plus extra transactions. */
} uvc_alt_t;

typedef struct {
    uint16_t version, width, height;
    uint8_t interface, format, frame, alt_count;
    uint32_t interval;
    uvc_alt_t alts[UVC_MAX_ALTS];
} uvc_info_t;

typedef struct {
    uint8_t* build;
    uint32_t size, filled;
    uint8_t fid, bad, started;
} uvc_assembler_t;

/* Returns 1 if the configuration contains a usable video stream. */
int uvc_parse(const uint8_t* configuration, uint32_t length, uvc_info_t* out);
/* Bytes per microframe described by a wMaxPacketSize value; 0 if invalid. */
uint32_t uvc_alt_bytes(uint16_t max_packet);
/* Smallest alternate carrying `payload` bytes, else the largest one. */
const uvc_alt_t* uvc_select_alt(const uvc_info_t* info, uint32_t payload);

void uvc_assembler_reset(uvc_assembler_t* a, uint8_t* build, uint32_t size);
/* Feed one transaction; a null packet marks a transfer error. Returns 1 when
 * `build` holds a complete frame, which the caller must consume (or swap out)
 * before the next call. */
int uvc_assemble(uvc_assembler_t* a, const uint8_t* packet, uint32_t length);

/* Convert packed YUY2 (BT.601) to 0x00RRGGBB. Width must be even. */
void uvc_yuy2_to_xrgb(const uint8_t* in, uint32_t* out, uint32_t pixels);
#endif
