#ifndef USB_UVC_H
#define USB_UVC_H
#include "uvc_proto.h"
#include "../../../system/user/camera_api.h"

/* USB host side: attach and detach follow enumeration; uvc_poll() starts,
 * services and stops the stream on the USB task. */
void uvc_attach(uint8_t address, const uvc_info_t* info);
void uvc_detach(uint8_t address);
void uvc_poll(void);

/* One owner (an application address space) may hold the camera. */
#define CAMERA_NONE (-1)
#define CAMERA_BUSY (-3)
int camera_open(uint32_t owner, user_camera_info_t* info);
void camera_close(uint32_t owner);
/* 1: copied a new frame; 0: none newer than the last read; -1: not open,
 * unplugged, too small a buffer, or the camera refused to stream. */
int camera_read(uint32_t owner, uint32_t* pixels, uint32_t capacity, user_camera_info_t* info);
#endif
