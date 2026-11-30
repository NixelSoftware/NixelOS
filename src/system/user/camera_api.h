#ifndef USER_CAMERA_API_H
#define USER_CAMERA_API_H
#include "../../kernel/types.h"
/* Frames are width*height packed 0x00RRGGBB pixels, never larger than this. */
#define USER_CAMERA_MAX_WIDTH 640u
#define USER_CAMERA_MAX_HEIGHT 480u
typedef struct {
    uint32_t width, height;
    uint32_t sequence; /* Frames captured since open; gaps mean skipped frames. */
} user_camera_info_t;
#endif
