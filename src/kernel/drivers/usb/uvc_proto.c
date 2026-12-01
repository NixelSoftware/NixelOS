/* Descriptor and payload layouts follow the USB Video Class 1.1 specification
 * and its uncompressed payload supplement. */
#include "uvc_proto.h"

#define CS_INTERFACE 0x24u
#define VC_HEADER 0x01u
#define VS_FORMAT_UNCOMPRESSED 0x04u
#define VS_FRAME_UNCOMPRESSED 0x05u
#define VS_COLORFORMAT 0x0du
#define VS_STILL_IMAGE_FRAME 0x03u

#define HEADER_FID 0x01u
#define HEADER_EOF 0x02u
#define HEADER_ERR 0x40u

static uint16_t get16(const uint8_t* p) { return p[0] | (uint16_t)p[1] << 8; }
static uint32_t get32(const uint8_t* p) { return get16(p) | (uint32_t)get16(p+2) << 16; }

uint32_t uvc_alt_bytes(uint16_t max_packet) {
    uint32_t size=max_packet&0x7ff, count=((max_packet>>11)&3)+1;
    return size && size<=1024 && count<=3 ? size*count : 0;
}

const uvc_alt_t* uvc_select_alt(const uvc_info_t* info, uint32_t payload) {
    const uvc_alt_t* fit=0;
    const uvc_alt_t* largest=0;
    for (unsigned i=0;i<info->alt_count;i++) {
        const uvc_alt_t* a=&info->alts[i];
        uint32_t bytes=uvc_alt_bytes(a->max_packet);
        if (!largest || bytes>uvc_alt_bytes(largest->max_packet)) largest=a;
        if (bytes>=payload && (!fit || bytes<uvc_alt_bytes(fit->max_packet))) fit=a;
    }
    return fit ? fit : largest;
}

/* Prefer 320x240; otherwise the smallest supported mode. */
static int better(uint32_t width,uint32_t height,const uvc_info_t* current) {
    if (!current->width) return 1;
    if (current->width==320 && current->height==240) return 0;
    if (width==320 && height==240) return 1;
    return width*height<(uint32_t)current->width*current->height;
}

int uvc_parse(const uint8_t* configuration, uint32_t length, uvc_info_t* out) {
    for (unsigned i=0;i<sizeof(*out);i++) ((uint8_t*)out)[i]=0;
    unsigned class_=0, subclass=0, number=0, alternate=0, yuy2=0, streaming_found=0;
    for (uint32_t off=0;off+2<=length;) {
        const uint8_t* d=configuration+off;
        uint32_t len=d[0];
        if (len<2 || len>length-off) return 0;
        if (d[1]==4 && len>=9) {
            number=d[2]; alternate=d[3]; class_=d[5]; subclass=d[6];
            yuy2=0;
        } else if (d[1]==CS_INTERFACE && class_==0x0e && len>=3) {
            if (subclass==1 && d[2]==VC_HEADER && len>=5 && !out->version) out->version=get16(d+3);
            /* Only the first streaming interface is used. */
            if (subclass==2 && (!streaming_found || number==out->interface)) {
                if (d[2]==VS_FORMAT_UNCOMPRESSED && len>=27) {
                    yuy2=d[5]=='Y' && d[6]=='U' && d[7]=='Y' && d[8]=='2';
                    if (yuy2) {
                        if (!streaming_found) { streaming_found=1; out->interface=number; }
                        yuy2=d[3];
                    }
                } else if (d[2]==VS_FRAME_UNCOMPRESSED && yuy2 && len>=26) {
                    uint32_t w=get16(d+5), h=get16(d+7), interval=get32(d+21);
                    if (w && h && !(w&1) && w<=UVC_MAX_WIDTH && h<=UVC_MAX_HEIGHT && better(w,h,out)) {
                        out->width=w; out->height=h; out->interval=interval;
                        out->format=yuy2; out->frame=d[3];
                    }
                } else if (d[2]!=VS_COLORFORMAT && d[2]!=VS_STILL_IMAGE_FRAME) {
                    yuy2=0; /* Frames of other formats (MJPEG etc.) follow. */
                }
            }
        } else if (d[1]==5 && len>=7 && class_==0x0e && subclass==2 && alternate &&
                   streaming_found && number==out->interface) {
            uint16_t mps=get16(d+4);
            if ((d[2]&0x80) && (d[2]&15) && (d[3]&3)==1 && uvc_alt_bytes(mps) &&
                out->alt_count<UVC_MAX_ALTS) {
                uvc_alt_t* a=&out->alts[out->alt_count++];
                a->alternate=alternate; a->endpoint=d[2]&15; a->max_packet=mps;
            }
        }
        off+=len;
    }
    return out->width && out->alt_count;
}

void uvc_assembler_reset(uvc_assembler_t* a, uint8_t* build, uint32_t size) {
    a->build=build; a->size=size; a->filled=0;
    a->fid=0; a->bad=0; a->started=0;
}

static int finish(uvc_assembler_t* a) {
    int complete=!a->bad && a->filled==a->size;
    a->filled=0; a->bad=0;
    return complete;
}

int uvc_assemble(uvc_assembler_t* a, const uint8_t* packet, uint32_t length) {
    if (!packet) { a->bad=1; return 0; }
    if (!length) return 0;
    if (length<2 || packet[0]<2 || packet[0]>length) { a->bad=1; return 0; }
    uint8_t header=packet[0], flags=packet[1], fid=flags&HEADER_FID;
    uint32_t data=length-header;
    int complete=0;
    /* A toggled frame ID ends a frame whose EOF flag never arrived. The new
     * frame's data in this packet then has nowhere to go, so it is dropped. */
    if (a->started && fid!=a->fid && a->filled) complete=finish(a);
    if (!a->started || fid!=a->fid) { a->filled=0; a->bad=0; }
    a->started=1; a->fid=fid;
    if (flags&HEADER_ERR) a->bad=1;
    if (data) {
        /* `build` still holds the frame being handed to the caller. */
        if (complete || data>a->size-a->filled) a->bad=1;
        else {
            for (uint32_t i=0;i<data;i++) a->build[a->filled+i]=packet[header+i];
            a->filled+=data;
        }
    }
    if ((flags&HEADER_EOF) && !complete) complete=finish(a);
    return complete;
}

static uint32_t clamp(int value) {
    return value<0 ? 0 : value>255 ? 255 : (uint32_t)value;
}

void uvc_yuy2_to_xrgb(const uint8_t* in, uint32_t* out, uint32_t pixels) {
    for (uint32_t i=0;i+1<pixels;i+=2,in+=4) {
        int d=in[1]-128, e=in[3]-128;
        int red=409*e+128, green=-100*d-208*e+128, blue=516*d+128;
        for (unsigned p=0;p<2;p++) {
            int c=298*(in[p*2]-16);
            out[i+p]=clamp((c+red)>>8)<<16 | clamp((c+green)>>8)<<8 | clamp((c+blue)>>8);
        }
    }
}
