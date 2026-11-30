/* Host tests for the hardware-independent half of the UVC driver. */
#include "../uvc_proto.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define LE16(v) ((v)&0xff), ((v)>>8)
#define LE32(v) ((v)&0xff), (((v)>>8)&0xff), (((v)>>16)&0xff), (((v)>>24)&0xff)
#define INTERFACE(n,alt,sub) 9,4,n,alt,(alt?1:0),0x0e,sub,0,0
#define YUY2_FORMAT(index) 27,0x24,0x04,index,2,'Y','U','Y','2',0,0,0x10,0,0x80,0,0,0xaa,0,0x38,0x9b,0x71,16,1,0,0,0,0
#define FRAME(sub,index,w,h) 30,0x24,sub,index,0,LE16(w),LE16(h),LE32(1000),LE32(2000),LE32(w*h*2),LE32(333333),1,LE32(333333)
#define ENDPOINT(mps) 7,5,0x81,5,LE16(mps),1

static const uint8_t camera[] = {
    9,2,0,0,2,1,0,0x80,50,
    INTERFACE(0,0,1),
    13,0x24,0x01,LE16(0x100),LE16(13),LE32(48000000),1,1,
    INTERFACE(1,0,2),
    YUY2_FORMAT(1),
    FRAME(0x05,1,640,480),
    FRAME(0x05,2,320,240),
    FRAME(0x05,3,160,120),
    /* An MJPEG format whose 320x240 frame must not replace the YUY2 one. */
    11,0x24,0x06,2,1,0,1,0,0,0,0,
    FRAME(0x07,9,320,240),
    INTERFACE(1,1,2), ENDPOINT(128),
    INTERFACE(1,2,2), ENDPOINT(1024),
    INTERFACE(1,3,2), ENDPOINT(0x1400), /* 3 x 1024 */
};

static void parsing(void) {
    uvc_info_t info;
    assert(uvc_parse(camera,sizeof(camera),&info));
    assert(info.version==0x100 && info.interface==1 && info.format==1 && info.frame==2);
    assert(info.width==320 && info.height==240 && info.interval==333333);
    assert(info.alt_count==3 && info.alts[0].endpoint==1);
    assert(uvc_alt_bytes(0x1400)==3072 && !uvc_alt_bytes(0) && !uvc_alt_bytes(0x1c00));
    assert(uvc_select_alt(&info,1000)->alternate==2);
    assert(uvc_select_alt(&info,128)->alternate==1);
    assert(uvc_select_alt(&info,9999)->alternate==3);
    /* Truncated descriptor, and a device without any video interface. */
    assert(!uvc_parse(camera,sizeof(camera)-1,&info));
    static const uint8_t storage[]={9,4,0,0,2,8,6,0x50,0, 7,5,0x81,2,0,2,0};
    assert(!uvc_parse(storage,sizeof(storage),&info));
}

static int feed(uvc_assembler_t* a,uint8_t flags,const char* data) {
    uint8_t packet[64]={2,flags};
    size_t n=strlen(data);
    memcpy(packet+2,data,n);
    return uvc_assemble(a,packet,2+n);
}

static void assembly(void) {
    uint8_t buffer[8];
    uvc_assembler_t a;
    uvc_assembler_reset(&a,buffer,8);
    assert(!feed(&a,0,"abcd"));
    assert(!uvc_assemble(&a,buffer,0));
    assert(feed(&a,2,"efgh") && !memcmp(buffer,"abcdefgh",8));
    assert(!feed(&a,2,""));                 /* trailing header-only packet */
    assert(!feed(&a,1,"1234"));             /* short frame is rejected */
    assert(!feed(&a,3,""));
    assert(!feed(&a,0,"abcd"));             /* transfer error spoils a frame */
    assert(!uvc_assemble(&a,0,0));
    assert(!feed(&a,2,"efgh"));
    assert(!feed(&a,1,"abcd") && !feed(&a,0x41,"") && !feed(&a,3,"efgh")); /* ERR bit */
    assert(!feed(&a,0,"abcdefgh") && !feed(&a,2,"x"));   /* overflow */
    assert(!feed(&a,1,"ABCD") && !feed(&a,1,"EFGH"));    /* no EOF: */
    assert(feed(&a,0,"") && !memcmp(buffer,"ABCDEFGH",8)); /* FID toggle ends it */
    uint8_t bogus[4]={12,0,0,0};
    assert(!uvc_assemble(&a,bogus,4));      /* header longer than packet */
    assert(!feed(&a,1,"abcdefg") && !feed(&a,3,""));
    assert(feed(&a,2,"abcdefgh"));          /* recovers */
}

static void conversion(void) {
    /* Video-range black and white, then saturated red. */
    static const uint8_t in[]={16,128,235,128, 81,90,81,240};
    uint32_t out[4];
    uvc_yuy2_to_xrgb(in,out,4);
    assert(out[0]==0x000000 && out[1]==0xffffff);
    assert(out[2]==out[3] && (out[2]>>16)>=254 && (out[2]&0xffff)<=0x0101);
}

int main(void) {
    parsing(); assembly(); conversion();
    puts("uvc tests passed");
    return 0;
}
