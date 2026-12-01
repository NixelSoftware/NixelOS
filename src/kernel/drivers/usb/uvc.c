/* USB Video Class camera: stream negotiation and frame hand-off. Only the
 * first camera on an EHCI root port is used. */
#include "uvc.h"
#include "ehci.h"
#include "../delay.h"
#include "../serial.h"
#include "../../mutex.h"
#include "../../mm.h"

#define SET_CUR 0x01u
#define GET_CUR 0x81u
#define VS_PROBE 0x01u
#define VS_COMMIT 0x02u
#define FRAME_PAGES ((UVC_MAX_FRAME_BYTES + 4095u) / 4096u)

/* camera_mutex guards the device, owner and ready frame. It is taken inside
 * the EHCI transfer lock, so never call into EHCI while holding it. */
static mutex_t camera_mutex;
static uvc_info_t device;
static uint8_t device_address, failed;
static uint32_t owner, session, sequence, consumed;
static uint8_t* ready;

/* USB task only. */
static uvc_assembler_t assembler;
static uint32_t streaming; /* Session being streamed, or zero. */
static uint8_t streaming_interface, streaming_address;
static uint8_t* build;

void uvc_attach(uint8_t address, const uvc_info_t* info) {
    MUTEX_GUARD(camera_mutex);
    if (device_address) return;
    device=*info; device_address=address; failed=0;
}
void uvc_detach(uint8_t address) {
    MUTEX_GUARD(camera_mutex);
    if (!address || address!=device_address) return;
    device_address=0; owner=0;
}

static void sink(const uint8_t* data, uint32_t length) {
    if (!uvc_assemble(&assembler,data,length)) return;
    MUTEX_GUARD(camera_mutex);
    uint8_t* swap=ready; ready=build; build=swap;
    assembler.build=build;
    sequence++;
}

static int class_request(uint8_t address, uint8_t request, uint8_t control,
                         uint8_t interface, uint8_t* data, uint16_t length) {
    usb_device_request_t r={request==GET_CUR ? 0xa1 : 0x21,request,(uint16_t)(control<<8),interface,length};
    return ehci_control(address,&r,data);
}
static int set_alternate(uint8_t address, uint8_t interface, uint8_t alternate) {
    usb_device_request_t r={0x01,11,alternate,interface,0};
    return ehci_control(address,&r,0)>=0;
}

static int start(uint8_t address, const uvc_info_t* info) {
    uint8_t probe[48];
    for (unsigned i=0;i<sizeof(probe);i++) probe[i]=0;
    uint16_t length=info->version>=0x150 ? 48 : info->version>=0x110 ? 34 : 26;
    probe[0]=1; /* Hold the frame interval fixed. */
    probe[2]=info->format; probe[3]=info->frame;
    for (unsigned i=0;i<4;i++) probe[4+i]=info->interval>>(8*i);
    if (class_request(address,SET_CUR,VS_PROBE,info->interface,probe,length)!=length) return 0;
    if (class_request(address,GET_CUR,VS_PROBE,info->interface,probe,length)<26) return 0;
    if (probe[2]!=info->format || probe[3]!=info->frame) return 0;
    uint32_t payload=probe[22]|(uint32_t)probe[23]<<8|(uint32_t)probe[24]<<16|(uint32_t)probe[25]<<24;
    if (class_request(address,SET_CUR,VS_COMMIT,info->interface,probe,length)!=length) return 0;
    const uvc_alt_t* alt=uvc_select_alt(info,payload);
    if (!alt || !set_alternate(address,info->interface,alt->alternate)) return 0;
    uvc_assembler_reset(&assembler,build,(uint32_t)info->width*info->height*2);
    usb_note("stream alt "); usb_note_hex(alt->alternate,1);
    usb_note(" payload "); usb_note_hex(payload,4); usb_note("\n");
    if (!ehci_iso_start(address,alt->endpoint,alt->max_packet,sink)) {
        usb_note("isochronous start failed\n");
        set_alternate(address,info->interface,0);
        return 0;
    }
    debug_print("[UVC] Streaming "); debug_hex(info->width); debug_print("x"); debug_hex(info->height);
    debug_print(" alt="); debug_hex(alt->alternate); debug_print(" payload="); debug_hex(payload); debug_print("\n");
    return 1;
}

void uvc_poll(void) {
    uvc_info_t info; uint8_t address; uint32_t wanted;
    {
        MUTEX_GUARD(camera_mutex);
        info=device; address=device_address;
        wanted=owner && address && !failed ? session : 0;
    }
    if (streaming && streaming!=wanted) {
        ehci_iso_stop();
        set_alternate(streaming_address,streaming_interface,0); /* Fails harmlessly if unplugged. */
        streaming=0;
        debug_print("[UVC] Stream stopped.\n");
    }
    if (!streaming && wanted) {
        if (start(address,&info)) {
            streaming=wanted; streaming_address=address; streaming_interface=info.interface;
        } else {
            MUTEX_GUARD(camera_mutex);
            if (session==wanted) failed=1;
            usb_note("camera found but refused to stream\n");
            debug_print("[UVC] Camera refused to stream.\n");
        }
    }
    if (streaming) ehci_iso_service();
}

int camera_open(uint32_t who, user_camera_info_t* info) {
    MUTEX_GUARD(camera_mutex);
    if (!who || !device_address) return CAMERA_NONE;
    if (owner && owner!=who) return CAMERA_BUSY;
    /* `build` and `ready` swap on the USB task, so allocate them only once. */
    static uint8_t allocated;
    if (!allocated) {
        if (!build) build=(uint8_t*)paging_alloc_contiguous(FRAME_PAGES);
        if (!ready) ready=(uint8_t*)paging_alloc_contiguous(FRAME_PAGES);
        if (!build || !ready) return CAMERA_NONE;
        allocated=1;
    }
    if (!owner) {
        owner=who; failed=0; sequence=consumed=0;
        if (!++session) session=1;
    }
    info->width=device.width; info->height=device.height; info->sequence=sequence;
    return 0;
}
void camera_close(uint32_t who) {
    MUTEX_GUARD(camera_mutex);
    if (who && owner==who) owner=0;
}
int camera_read(uint32_t who, uint32_t* pixels, uint32_t capacity, user_camera_info_t* info) {
    MUTEX_GUARD(camera_mutex);
    uint32_t count=(uint32_t)device.width*device.height;
    if (!who || owner!=who || !device_address || failed || capacity<count*4) return -1;
    info->width=device.width; info->height=device.height; info->sequence=sequence;
    if (sequence==consumed) return 0;
    uvc_yuy2_to_xrgb(ready,pixels,count);
    consumed=sequence;
    return 1;
}
