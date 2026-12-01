/* Live preview for the first USB camera. When there is none, or with the
 * argument "info", shows the USB report instead. */
#include "../../system/user/sys_api.h"

#define W 322
#define H 260

static uint32_t window;

static void draw(int op,int x,int y,int w,int h,uint32_t color,const char* text) {
    user_window_draw_t d={0};
    d.operation=op; d.x=x; d.y=y; d.width=w; d.height=h;
    d.color=color; d.text=text;
    sys_window_draw(window,&d);
}
static void message(const char* text) {
    draw(USER_WINDOW_DRAW_BEGIN,0,0,0,0,0,0);
    draw(USER_WINDOW_DRAW_FILL,1,18,W-2,H-19,0x10141C,0);
    draw(USER_WINDOW_DRAW_TEXT,12,40,0,0,0xDCE8FA,text);
    sys_window_present(window);
}
static void print(const char* s) {
    uint32_t length=0; while (s[length]) length++;
    sys_write(s,length);
}

/* Space pages through the report; Esc or q closes it. */
#define REPORT_COLUMNS 60u
#define REPORT_LINES 24u
static char report[8192];
static void show_report(const char* heading) {
    user_window_desc_t description={40,30,540,440,"USB report"};
    int handle=sys_window_create(&description);
    if (handle<0) { print("camera: cannot create window\n"); return; }
    window=(uint32_t)handle;
    int32_t length=sys_usb_report(report,sizeof(report));
    if (length<0) length=0;
    uint32_t start=0, next=0;
    int running=1, redraw=1;
    while (running) {
        user_window_event_t event;
        while (sys_window_poll(window,&event)>0) {
            if (event.type==USER_WINDOW_EVENT_CLOSE ||
                (event.type==USER_WINDOW_EVENT_KEY && (event.key==27 || event.key=='q'))) running=0;
            else if (event.type==USER_WINDOW_EVENT_KEY && event.key==' ') {
                start=next<(uint32_t)length ? next : 0; redraw=1;
            } else if (event.type==USER_WINDOW_EVENT_REDRAW) redraw=1;
        }
        if (!running) break;
        if (redraw) {
            draw(USER_WINDOW_DRAW_BEGIN,0,0,0,0,0,0);
            draw(USER_WINDOW_DRAW_FILL,1,18,538,421,0x10141C,0);
            draw(USER_WINDOW_DRAW_TEXT,10,26,0,0,0xFFD479,heading);
            next=start;
            for (uint32_t line=0; line<REPORT_LINES && next<(uint32_t)length; line++) {
                char text[REPORT_COLUMNS+1];
                uint32_t n=0;
                while (next<(uint32_t)length && report[next]!='\n' && n<REPORT_COLUMNS) text[n++]=report[next++];
                if (next<(uint32_t)length && report[next]=='\n') next++;
                text[n]=0;
                draw(USER_WINDOW_DRAW_TEXT,10,46+(int)line*15,0,0,0xDCE8FA,text);
            }
            draw(USER_WINDOW_DRAW_TEXT,10,420,0,0,0xFFD479,
                 next<(uint32_t)length ? "MORE: press Space and photograph each page" : "END (Space returns to start)");
            sys_window_present(window);
            redraw=0;
        }
        sys_yield();
    }
    sys_window_close(window);
}

void user_main(const char* args) {
    if (args && args[0]=='i') { show_report("USB report"); return; }
    user_camera_info_t info;
    int result=sys_camera_open(&info);
    if (result) {
        if (result==-3) print("camera: in use by another app\n");
        else show_report("No camera found");
        return;
    }
    uint32_t bytes=info.width*info.height*4;
    uint32_t* pixels=(uint32_t*)sys_memory_alloc(bytes);
    user_window_desc_t description={80,60,W,H,"Camera"};
    int handle=pixels ? sys_window_create(&description) : -1;
    if (handle<0) {
        print("camera: cannot create window\n");
        sys_camera_close();
        return;
    }
    window=(uint32_t)handle;
    user_window_draw_t resizable={0};
    resizable.operation=USER_WINDOW_RESIZABLE; resizable.pressed=1;
    sys_window_draw(window,&resizable);

    const char* status="Starting camera...";
    int live=0, running=1, redraw=1;
    while (running) {
        user_window_event_t event;
        while (sys_window_poll(window,&event)>0) {
            if (event.type==USER_WINDOW_EVENT_CLOSE ||
                (event.type==USER_WINDOW_EVENT_KEY && (event.key==27 || event.key=='q'))) running=0;
            else if (event.type==USER_WINDOW_EVENT_REDRAW) redraw=1;
        }
        if (!running) break;
        result=live<0 ? 0 : sys_camera_read(pixels,bytes,&info);
        if (result<0) {
            status="Camera stopped. Run: camera info";
            live=-1; redraw=1;
            sys_camera_close();
        } else if (result>0) {
            live=1; redraw=1;
        }
        if (redraw) {
            if (live>0) {
                user_window_draw_t d={0};
                d.operation=USER_WINDOW_DRAW_PIXELS_SCALED;
                d.width=(int32_t)info.width; d.height=(int32_t)info.height;
                d.data=(const uint8_t*)pixels; d.data_length=bytes;
                sys_window_draw(window,&d);
                sys_window_present(window);
            } else message(status);
            redraw=0;
        }
        sys_yield();
    }
    sys_camera_close();
    sys_window_close(window);
}
