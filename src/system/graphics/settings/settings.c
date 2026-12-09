#include "../../../kernel/net/ntp.h"
#include "../../services/audio/mixer.h"
#include "settings.h"
#include "../wm/wm.h"
#include "../wm/desktop_wallpaper.h"
#include "../wm/screensaver.h"
#include "../../i18n/i18n.h"
#ifdef BOARD_IPHONE3G
#include "../wm/touchui.h"
#endif
#include "../../../kernel/fs.h"
#include "../wm/theme.h"
#include "../../../kernel/drivers/display.h"
#include "../../../kernel/drivers/display/font.h"
#include "../../../kernel/hal/video.h"
#include "../../../kernel/hal/audio.h"
#include "../../../kernel/hal/net.h"
#include "../../../kernel/hal/wifi.h"
#include "../../../kernel/task.h"
#include "../../../kernel/mutex.h"

static Window window;
static int tab, mode, busy, network_action;
static unsigned wifi_scroll, wifi_selected;
static char wallpaper_files[2 * FS_MAX_FILES][FS_MAX_FILENAME];
static uint8_t wallpaper_types[FS_MAX_FILES];
static int wallpaper_count, wallpaper_index;
static int wallpaper_name_index(const char* name) {
    for (int i = 0; i < wallpaper_count; i++) {
        int j = 0;
        while (wallpaper_files[i][j] && wallpaper_files[i][j] == name[j]) j++;
        if (!wallpaper_files[i][j] && !name[j]) return i;
    }
    return -1;
}
static void list_wallpapers(const char* path) {
    char (*files)[FS_MAX_FILENAME] = wallpaper_files + wallpaper_count;
    int count = fs_list_dir_types(path, files, wallpaper_types);
    for (int i = 0; i < count; i++) {
        char* name = files[i];
        if ((wallpaper_types[i] & FS_ATTR_DIRECTORY) || !desktop_wallpaper_valid_name(name) ||
            wallpaper_name_index(name) >= 0) continue;
        if (wallpaper_files[wallpaper_count] != name) {
            int j = 0; do { wallpaper_files[wallpaper_count][j] = name[j]; } while (name[j++]);
        }
        wallpaper_count++;
    }
}
static void refresh_wallpapers(void) {
    char path[FS_MAX_PATH];
    wallpaper_count = 0;
    if (fs_home_path(WALLPAPER_USER_DIR, path)) list_wallpapers(path);
    list_wallpapers(WALLPAPER_SHARED_DIR);
    wallpaper_index = wallpaper_name_index(desktop_wallpaper_name());
    if (wallpaper_index < 0) wallpaper_index = 0;
}
static char wifi_password[64];
static void clear_password(void) {
    volatile char* p=wifi_password;
    for(unsigned i=0;i<sizeof(wifi_password);i++) p[i]=0;
}
static char manual[3][16];
static int field = -1, replace_field;
static uint32_t saved_volume = 75;
typedef struct { const char* locale; const char* label; const char* updated; const char* not_saved; } language_t;
static const language_t languages[] = {
    {"en",    "English",            "Language updated.", "Language applied, but could not be saved."},
    {"pt_BR", "Português (Brasil)", "Idioma atualizado.", "Idioma aplicado, mas nao foi possivel salvar."},
    {"el",    "Ελληνικά",           "Η γλώσσα ενημερώθηκε.", "Η γλώσσα εφαρμόστηκε, αλλά δεν αποθηκεύτηκε."},
    {"ru",    "Русский",            "Язык обновлён.", "Язык применён, но не сохранён."},
    {"ar",    "العربية",            "تم تحديث اللغة.", "تم تطبيق اللغة لكن تعذر حفظها."},
    {"fa",    "فارسی",              "زبان به‌روزرسانی شد.", "زبان اعمال شد اما ذخیره نشد."},
    {"he",    "עברית",              "השפה עודכנה.", "השפה הוחלה אך לא נשמרה."},
};
#define LANGUAGE_COUNT ((int)(sizeof(languages) / sizeof(languages[0])))
static int language_index(void) {
    for (int i = 0; i < LANGUAGE_COUNT; i++)
        if (i18n_locale_is(languages[i].locale)) return i;
    return 0;
}
static const char* message = "Nothing to report.";
static uint64_t message_expires;
static void set_message(const char* text) {
    message = text;
    message_expires = scheduler_clock() + 3000000000ull;
}
static uint32_t widths[] = {640, 800, 1024, 1280, 1920, 0};
static uint32_t heights[] = {480, 600, 768, 720, 1080, 0};
static int mode_count = 5;
static const char* modes[] = {"640 x 480", "800 x 600", "1024 x 768", "1280 x 720", "1920 x 1080", "Panel native"};

static int mobile_layout;
static int X(int x) { return mobile_layout ? (x * 2) / 3 : x; }
static int W(int w) { return mobile_layout ? (w * 2) / 3 : w; }
static void text(int x, int y, const char* s, uint32_t color) {
    draw_string(window.x + X(x), window.y + y, s, color);
}
static void button(int x, int y, int w, const char* s, int selected) {
    int bx = X(x), bw = W(w);
    display_fill_rect(window.x + bx, window.y + y, bw, 28,
                      selected ? COLOR_ACCENT : COLOR_SURFACE_BORDER);
    draw_string(window.x + bx + 8, window.y + y + 7, s,
                selected ? COLOR_MODERN_BG : COLOR_TEXT_PRIMARY);
}
static char* number(char* out, uint32_t value) {
    char digits[10]; int n = 0;
    do { digits[n++] = '0' + value % 10; value /= 10; } while (value);
    while (n) *out++ = digits[--n];
    *out = 0; return out;
}
static void format_ip(char* buf, uint32_t ip) {
    char* p = buf;
    for (int i = 3; i >= 0; i--) {
        p = number(p, (ip >> (i * 8)) & 255);
        if (i) *p++ = '.';
    }
    *p = 0;
}
static void load_manual(void) {
    uint32_t mask, gateway;
    sys_net_get_configuration(&mask, &gateway, 0);
    format_ip(manual[0], sys_net_get_ip_address());
    format_ip(manual[1], mask); format_ip(manual[2], gateway);
    field = -1;
}
static int parse_ip(const char* s, uint32_t* out) {
    uint32_t ip = 0;
    for (int i = 0; i < 4; i++) {
        uint32_t value = 0; int digits = 0;
        while (*s >= '0' && *s <= '9') {
            value = value * 10 + *s++ - '0';
            if (++digits > 3 || value > 255) return 0;
        }
        if (!digits || (i < 3 ? *s++ != '.' : *s != 0)) return 0;
        ip = (ip << 8) | value;
    }
    *out = ip; return 1;
}
static void apply_manual(void) {
    uint32_t ip, mask, gateway;
    if (busy) return;
    if (!parse_ip(manual[0], &ip) || !parse_ip(manual[1], &mask) ||
        !parse_ip(manual[2], &gateway)) {
        set_message("Enter valid IPv4 values (gateway: 0.0.0.0 if none).");
    } else if (!sys_net_set_manual_configuration(ip, mask, gateway)) {
        set_message("Check adapter, address, mask and gateway subnet.");
    } else { set_message("Manual network configuration applied."); field = -1; }
    request_redraw();
}
static char time_fields[3][128];
static void load_time(void) {
    const char* server = time_server();
    int i = 0; do { time_fields[0][i] = server[i]; } while (server[i++]);
    rtc_time_t t; rtc_get_time(&t);
    char* p = number(time_fields[1], t.year);
    *p++ = '-'; *p++ = '0'+t.month/10; *p++ = '0'+t.month%10;
    *p++ = '-'; *p++ = '0'+t.day/10; *p++ = '0'+t.day%10;
    *p++ = ' '; *p++ = '0'+t.hour/10; *p++ = '0'+t.hour%10;
    *p++ = ':'; *p++ = '0'+t.minute/10; *p++ = '0'+t.minute%10;
    *p++ = ':'; *p++ = '0'+t.second/10; *p++ = '0'+t.second%10; *p = 0;
    int offset = time_zone_offset(); p = time_fields[2];
    *p++ = offset < 0 ? '-' : '+'; if (offset < 0) offset = -offset;
    *p++ = '0'+offset/60/10; *p++ = '0'+offset/60%10;
    *p++ = ':'; *p++ = '0'+offset%60/10; *p++ = '0'+offset%60%10; *p = 0;
}
static int decimal(const char* p, int n) {
    int v = 0; for (int i = 0; i < n; i++) {
        if (p[i] < '0' || p[i] > '9') return -1;
        v = v * 10 + p[i] - '0';
    } return v;
}
static void apply_time(void) {
    const char* z = time_fields[2]; int len = 0; while (z[len]) len++;
    int h = decimal(z+1,2), m = decimal(z+4,2);
    if (len != 6 || (z[0] != '+' && z[0] != '-') || z[3] != ':' || h < 0 || m < 0 || m > 59) {
        set_message("Timezone must be +HH:MM or -HH:MM."); return;
    }
    int offset = (h*60+m) * (z[0] == '-' ? -1 : 1);
    int result = time_configure(time_sync_enabled(),time_fields[0],offset);
    set_message(!result ? "Invalid server or timezone (-12:00 to +14:00)." : result < 0 ? "Applied, but could not save time settings." : "Time settings saved.");
}
static void set_manual_time(void) {
    const char* p = time_fields[1]; int len = 0; while (p[len]) len++;
    if (len != 19 || p[4]!='-' || p[7]!='-' || p[10]!=' ' || p[13]!=':' || p[16]!=':') {
        set_message("Use YYYY-MM-DD HH:MM:SS."); return;
    }
    int y=decimal(p,4), m=decimal(p+5,2), d=decimal(p+8,2), h=decimal(p+11,2), min=decimal(p+14,2), sec=decimal(p+17,2);
    if (y<1970 || y>2099 || m<1 || m>12 || d<1 || d>31 || h<0 || h>23 || min<0 || min>59 || sec<0 || sec>59) { set_message("Invalid date or time."); return; }
    if (time_sync_enabled()) { set_message("Disable automatic sync to set time manually."); return; }
    rtc_time_t t = {sec,min,h,d,m,y};
    set_message(time_set_local(&t) ? "Local time updated." : "Invalid date or time (1970-2099).");
}
static void key(Window* win, char c) {
    (void)win;
    if (tab == 6 && !busy) {
        il_network_t network;
        if(!sys_wifi_get_network(wifi_selected,&network) || network.security!=IL_SECURITY_WPA2_PSK) return;
        unsigned n=0; while(wifi_password[n]) n++;
        if(c=='\b' || c==127) { if(n) wifi_password[n-1]=0; }
        else if(c>=32 && c<=126 && n<63) { wifi_password[n]=c; wifi_password[n+1]=0; }
        request_redraw(); return;
    }
    if (tab == 3) {
        if (c == '\t') { field = (field + 1) % 3; replace_field = 1; }
        else if (c == '\r' || c == '\n') { if (field == 1) set_manual_time(); else apply_time(); }
        else if (field >= 0 && field < 3) {
            char* p = time_fields[field]; int n = 0; while (p[n]) n++;
            if (c == '\b' || c == 127) { if (replace_field) n = 0; else if (n) n--; p[n] = 0; replace_field = 0; }
            else if (c >= 32 && c <= 126) { if (replace_field) n = 0; replace_field = 0; if (n < 127) { p[n++] = c; p[n] = 0; } }
        }
        request_redraw(); return;
    }
    if (tab != 1 || busy) return;
    if (c == '\t') { field = (field + 1) % 3; replace_field = 1; }
    else if (c == '\n' || c == '\r') apply_manual();
    else if (field >= 0) {
        int n = 0; while (manual[field][n]) n++;
        if (c == '\b' || c == 127) {
            if (replace_field) n = 0;
            else if (n) n--;
            manual[field][n] = 0; replace_field = 0;
        } else if ((c >= '0' && c <= '9') || c == '.') {
            if (replace_field) n = 0;
            replace_field = 0;
            if (n < 15) { manual[field][n++] = c; manual[field][n] = 0; }
        }
    }
    request_redraw();
}
static void draw(Window* win) {
    (void)win;
    display_fill_rect(window.x + 2, window.y + 23, window.w - 4, window.h - 25, COLOR_SURFACE);
    button(12, 36, 88, "Display", tab == 0);
    button(104, 36, 88, "Network", tab == 1 || tab == 5 || tab == 6);
    button(196, 36, 88, "Sound", tab == 2);
    button(288, 36, 88, "Time", tab == 3);
    button(380, 36, 88, "Screen", tab == 4);
    if (tab == 0) {
        char buf[40], *p = number(buf, SCREEN_WIDTH); *p++ = 'x'; number(p, SCREEN_HEIGHT);
        text(20, 88, "Current resolution", COLOR_TEXT_MUTED); text(210, 88, buf, COLOR_TEXT_PRIMARY);
        const video_framebuffer_t* fb = video_get_framebuffer();
        text(20, 116, fb ? fb->driver_name : "No display driver", COLOR_TEXT_MUTED);
        text(20, 156, "Choose resolution", COLOR_TEXT_PRIMARY);
        button(20, 188, 40, "<", 0); button(72, 188, 220, modes[mode], 0);
        button(304, 188, 40, ">", 0); button(356, 188, 104, "Apply", 0);
        int state = video_resolution_status();
        text(20, 244, state == 1 ? "Applying resolution..." : state == -1 ?
             "This display could not apply the mode." : state == 2 ? "Resolution applied." :
             video_can_set_resolution() ? "Choose a mode and click Apply." :
             "Firmware mode: resolution switching unavailable.", COLOR_TEXT_MUTED);
        text(20, 278, "Wallpaper", COLOR_TEXT_PRIMARY);
        button(240, 270, 104, "Zoom", desktop_wallpaper_mode() == WALLPAPER_MODE_ZOOM);
        button(356, 270, 104, "Stretch", desktop_wallpaper_mode() == WALLPAPER_MODE_STRETCH);
        button(20, 306, 40, "<", 0);
        button(72, 306, 220, wallpaper_count ? wallpaper_files[wallpaper_index] : "No BMP images", 0);
        button(304, 306, 40, ">", 0); button(356, 306, 104, "Apply", 0);
    } else if (tab == 1) {
        const char* name = 0; sys_net_get_device_info(0, 0, &name);
        text(20, 88, name ? name : "No network adapter", COLOR_TEXT_PRIMARY);
        text(20, 116, sys_net_is_ready() ? "Adapter enabled" : "Adapter disabled / unavailable", COLOR_TEXT_MUTED);
        uint32_t mask, gateway; uint8_t leased;
        sys_net_get_configuration(&mask, &gateway, &leased);
        const char* labels[] = {"IP address", "Subnet mask", "Gateway"};
        for (int i = 0; i < 3; i++) {
            int y = 144 + i * 36;
            text(20, y + 7, labels[i], COLOR_TEXT_MUTED);
            display_fill_rect(window.x + X(158), window.y + y, W(302), 28,
                              field == i ? COLOR_SURFACE_BORDER : COLOR_MODERN_BG);
            text(166, y + 7, manual[i], field == i ? COLOR_ACCENT : COLOR_TEXT_PRIMARY);
        }
        text(20, 254, leased ? "DHCP lease acquired" : sys_net_get_ip_address() ?
             "Manual configuration" : "No address: renew DHCP or enter values above.", COLOR_TEXT_MUTED);
        button(20, 276, 140, "Enable", 0); button(172, 276, 140, "Disable", 0);
        button(324, 276, 136, "Renew DHCP", 0);
        button(20, 310, 200, "Apply manual settings", 0);
        button(232, 310, 228, "Wi-Fi settings", 0);
    } else if (tab == 6) {
        il_network_t network;
        text(20,88,"Connect to Wi-Fi",COLOR_TEXT_PRIMARY);
        if(sys_wifi_get_network(wifi_selected,&network)) {
            char name[33];
            for(unsigned i=0;i<network.ssid_length;i++) name[i]=network.ssid[i]>=32 && network.ssid[i]<127 ? network.ssid[i] : '?';
            name[network.ssid_length]=0; text(20,124,name,COLOR_TEXT_PRIMARY);
            if(network.security==IL_SECURITY_WPA2_PSK) {
                text(20,164,"Password",COLOR_TEXT_MUTED);
                display_fill_rect(window.x+X(20),window.y+192,W(440),28,COLOR_MODERN_BG);
                char masked[40]; unsigned n=0;
                while(n<39 && wifi_password[n]) { masked[n]='*'; n++; }
                masked[n]=0; text(28,199,masked,COLOR_TEXT_PRIMARY);
            } else text(20,164,"Open network",COLOR_TEXT_MUTED);
        }
        button(20,276,212,"Connect",0); button(244,276,216,"Back",0);
    } else if (tab == 5) {
        text(20, 88, "Wi-Fi", COLOR_TEXT_PRIMARY);
        text(20, 120, sys_wifi_status_text(), COLOR_TEXT_MUTED);
        unsigned count = sys_wifi_network_count();
        if (wifi_scroll >= count) wifi_scroll = 0;
        if (!count) text(20, 156, "Scan to find nearby networks.", COLOR_TEXT_MUTED);
        for (unsigned i = 0; i < 4 && wifi_scroll + i < count; i++) {
            il_network_t network;
            if (!sys_wifi_get_network(wifi_scroll + i,&network)) continue;
            char name[33];
            unsigned n = network.ssid_length;
            for (unsigned j = 0; j < n; j++) name[j] = network.ssid[j] >= 32 && network.ssid[j] < 127 ? network.ssid[j] : '?';
            name[n] = 0;
            text(20, 156 + (int)i * 24, n ? name : "Hidden network", COLOR_TEXT_PRIMARY);
            text(300, 156 + (int)i * 24, network.security == IL_SECURITY_OPEN ? "Open" :
                network.security == IL_SECURITY_WPA2_PSK ? "WPA2" : "Protected", COLOR_TEXT_MUTED);
        }
        if (count > 4) {
            button(20, 244, 104, "Previous", 0);
            char summary[32], *p = number(summary,count);
            const char* suffix = " networks";
            while (*suffix) *p++ = *suffix++;
            *p = 0; text(172, 252, summary, COLOR_TEXT_MUTED);
            button(356, 244, 104, "Next", 0);
        }
        button(20, 276, 212, "Detect adapter", 0);
        button(244, 276, 216, "Scan networks", 0);
        button(20, 310, 212, "Network settings", 0);
        if(sys_wifi_is_connected()) button(244,310,216,"Disconnect",0);
    } else if (tab == 3) {
        text(20, 82, time_sync_status(), COLOR_TEXT_PRIMARY);
        button(20,104,280,time_sync_enabled() ? "Automatic sync: enabled" : "Automatic sync: disabled",time_sync_enabled());
        button(312,104,148,"Sync now",0);
        const char* labels[] = {"Time server", "Local date/time", "UTC offset"};
        for (int i = 0; i < 3; i++) {
            int y = 148 + i*48;
            text(20,y+7,labels[i],COLOR_TEXT_MUTED);
            display_fill_rect(window.x+X(158),window.y+y,W(302),28,field == i ? COLOR_SURFACE_BORDER : COLOR_MODERN_BG);
            char visible[36]; int j = 0;
            while (j < 35 && time_fields[i][j]) { visible[j] = time_fields[i][j]; j++; }
            visible[j] = 0;
            text(166,y+7,visible,field == i ? COLOR_ACCENT : COLOR_TEXT_PRIMARY);
        }
        text(20,282,"Timezone: fixed UTC offset, e.g. +03:00",COLOR_TEXT_MUTED);
        button(20,310,210,"Save server / timezone",0);
        button(242,310,218,"Set manual date/time",0);
    } else if (tab == 4) {
        text(20, 84, "Screensaver", COLOR_TEXT_PRIMARY);
        text(20, 112, "Activate after", COLOR_TEXT_MUTED);
        button(20, 132, 92, "Off", screensaver_timeout() == 0);
        button(120, 132, 92, "1 min", screensaver_timeout() == 60);
        button(220, 132, 92, "5 min", screensaver_timeout() == 300);
        button(320, 132, 92, "15 min", screensaver_timeout() == 900);
        text(20, 180, "Style", COLOR_TEXT_MUTED);
        button(20, 200, 104, "Bounce", screensaver_style() == 0);
        button(132, 200, 104, "Starfield", screensaver_style() == 1);
        button(244, 200, 104, "Clock", screensaver_style() == 2);
        button(356, 200, 104, "Pipes", screensaver_style() == 3);
        text(20, 244, "Any key or mouse movement wakes the screen.", COLOR_TEXT_MUTED);
        button(20, 270, 200, "Preview now", 0);
        text(20, 300, "Language", COLOR_TEXT_MUTED);
        button(20, 316, 40, "<", 0);
        button(72, 316, 220, languages[language_index()].label, 0);
        button(304, 316, 40, ">", 0);
    } else {
        uint32_t count = audio_device_count(), device = audio_device_selected();
        text(20, 88, "Output device", COLOR_TEXT_MUTED);
        const char* name = count ? audio_device_name(device) : 0;
        text(20, 116, name ? name : "No audio device", COLOR_TEXT_PRIMARY);
        button(20, 152, 220, "Next output device", 0);
        char buf[16]; char* p = number(buf, audio_get_volume()); *p++ = '%'; *p = 0;
        text(20, 208, "Master volume", COLOR_TEXT_MUTED); text(200, 208, buf, COLOR_TEXT_PRIMARY);
        button(20, 244, 64, "-", 0); button(96, 244, 64, "+", 0);
        button(172, 244, 140, audio_get_volume() ? "Mute" : "Unmute", 0);
    }
    text(20, 352, busy ? "Updating network..." : message, COLOR_TEXT_MUTED);
}
static void network_worker(void* arg) {
    (void)arg;
    if (network_action == 6) {
        unsigned length=0; while(wifi_password[length]) length++;
        const char* result=sys_wifi_connect(wifi_selected,(const uint8_t*)wifi_password,length);
        MUTEX_GUARD(kernel_mutex);
        clear_password(); set_message(result); tab=4;
    } else if (network_action == 7) sys_wifi_disconnect();
    else if (network_action == 4) sys_wifi_probe();
    else if (network_action == 5) {
        const char* result = sys_wifi_scan();
        MUTEX_GUARD(kernel_mutex);
        set_message(result);
    } else if (network_action == 1) {
        if (!sys_net_is_ready() && sys_net_init(0)) sys_net_initialize_stack();
        if (sys_net_is_ready()) sys_net_configure_address();
    } else if (network_action == 2) sys_net_shutdown();
    else if (sys_net_is_ready()) sys_net_configure_address();
    MUTEX_GUARD(kernel_mutex);
    uint8_t leased;
    sys_net_get_configuration(0, 0, &leased);
    load_manual();
    busy = 0;
    request_redraw();
}
static int hit(int x, int y, int bx, int by, int w) {
    return x >= bx && x < bx + w && y >= by && y < by + 28;
}
static void mouse(Window* win, int32_t x, int32_t y, uint8_t buttons) {
    (void)win;
    if (!(buttons & 1)) return;
    if (mobile_layout) x = (x * 3) / 2;
    for (int i = 0; i < 5; i++) if (hit(x, y, 12 + i * 92, 36, 88)) {
        if(!busy) clear_password();
        tab = i; field = -1; if (tab == 3) load_time(); if (tab == 0) refresh_wallpapers();
    }
    if (tab == 0) {
        if (hit(x,y,20,188,40)) mode = (mode + mode_count - 1) % mode_count;
        if (hit(x,y,304,188,40)) mode = (mode + 1) % mode_count;
        if (hit(x,y,356,188,104)) video_request_resolution(widths[mode], heights[mode]);
        int zoom = hit(x,y,240,270,104), stretch = hit(x,y,356,270,104);
        if (zoom || stretch) {
            int result = desktop_wallpaper_set_mode(zoom ? WALLPAPER_MODE_ZOOM : WALLPAPER_MODE_STRETCH);
            set_message(result == 1 ? "Wallpaper fit changed." : "Applied, but could not save the fit.");
        }
        if (wallpaper_count && hit(x,y,20,306,40)) wallpaper_index = (wallpaper_index + wallpaper_count - 1) % wallpaper_count;
        if (wallpaper_count && hit(x,y,304,306,40)) wallpaper_index = (wallpaper_index + 1) % wallpaper_count;
        if (wallpaper_count && hit(x,y,356,306,104)) {
            int result = desktop_wallpaper_select(wallpaper_files[wallpaper_index]);
            set_message(result == 1 ? "Wallpaper applied." : result == 2 ?
                "Applied, but could not save selection." : "Could not load this BMP image.");
        }
    } else if (tab == 1 && !busy) {
        for (int i = 0; i < 3; i++) if (hit(x,y,158,144 + i * 36,302)) {
            field = i; replace_field = 1;
        }
        if (hit(x,y,232,310,228)) { tab = 5; field = -1; }
        if (hit(x,y,20,310,200)) apply_manual();
        int action = hit(x,y,20,276,140) ? 1 : hit(x,y,172,276,140) ? 2 : hit(x,y,324,276,136) ? 3 : 0;
        if (action) {
            network_action = action; busy = 1;
            if (task_create(network_worker, 0, "settings-net") < 0) {
                busy = 0; set_message("Unable to start network task.");
            }
        }
    } else if (tab == 6 && !busy) {
        if(hit(x,y,244,276,216)) { clear_password(); tab=5; }
        else if(hit(x,y,20,276,212)) {
            network_action=6; busy=1;
            if(task_create(network_worker,0,"settings-wifi-connect")<0) {
                busy=0; clear_password(); set_message("Unable to start Wi-Fi task.");
            }
        }
    } else if (tab == 5 && !busy) {
        unsigned count = sys_wifi_network_count();
        for(unsigned i=0;i<4 && wifi_scroll+i<count;i++) {
            if(x>=20 && x<460 && y>=152+(int)i*24 && y<172+(int)i*24) {
                il_network_t network;
                if(sys_wifi_get_network(wifi_scroll+i,&network) && network.security!=IL_SECURITY_UNSUPPORTED) {
                    wifi_selected=wifi_scroll+i; clear_password(); tab=6;
                }
            }
        }
        if (count > 4 && hit(x,y,20,244,104)) wifi_scroll = wifi_scroll >= 4 ? wifi_scroll - 4 : 0;
        if (count > 4 && hit(x,y,356,244,104) && wifi_scroll + 4 < count) wifi_scroll += 4;
        if (hit(x,y,20,310,212)) { tab = 1; load_manual(); }
        int action = hit(x,y,20,276,212) ? 4 : hit(x,y,244,276,216) ? 5 :
            hit(x,y,244,310,216) && sys_wifi_is_connected() ? 7 : 0;
        if (action) {
            network_action = action; busy = 1;
            if (task_create(network_worker, 0, "settings-wifi") < 0) {
                busy = 0; set_message("Unable to start Wi-Fi task.");
            }
        }
    } else if (tab == 3) {
        for (int i=0; i<3; i++) if (hit(x,y,158,148+i*48,302)) { field=i; replace_field=1; }
        if (hit(x,y,20,104,280)) {
            int result = time_configure(!time_sync_enabled(),time_server(),time_zone_offset());
            if (result < 0) set_message("Applied, but could not save time settings.");
        }
        if (hit(x,y,312,104,148) && time_sync_enabled()) time_sync_now();
        if (hit(x,y,20,310,210)) apply_time();
        if (hit(x,y,242,310,218)) set_manual_time();
    } else if (tab == 4) {
        int seconds = hit(x,y,20,132,92) ? 0 : hit(x,y,120,132,92) ? 60 :
            hit(x,y,220,132,92) ? 300 : hit(x,y,320,132,92) ? 900 : -1;
        if (seconds >= 0) {
            int saved = screensaver_set_timeout(seconds);
            set_message(!saved ? "Applied, but could not save the timeout." :
                seconds ? "Screensaver timeout saved." : "Screensaver disabled.");
        }
        int new_style = hit(x,y,20,200,104) ? 0 : hit(x,y,132,200,104) ? 1 :
            hit(x,y,244,200,104) ? 2 : hit(x,y,356,200,104) ? 3 : -1;
        if (new_style >= 0) {
            int saved = screensaver_set_style(new_style);
            set_message(saved ? "Screensaver style saved." :
                "Applied, but could not save the style.");
        }
        if (hit(x,y,20,270,200)) {
            screensaver_activate();
            request_redraw();
        }
        if (hit(x,y,20,316,40) || hit(x,y,304,316,40)) {
            int step = hit(x,y,304,316,40) ? 1 : LANGUAGE_COUNT - 1;
            const language_t* next = &languages[(language_index() + step) % LANGUAGE_COUNT];
            i18n_set_locale(next->locale);
            i18n_apply_keymap();
            set_message(i18n_save_user() ? next->updated : next->not_saved);
        }
    } else if (tab == 2) {
        uint32_t volume = audio_get_volume(), count = audio_device_count();
        if (hit(x,y,20,152,220) && count) {
            set_message(audio_mixer_device_select((audio_device_selected() + 1) % count) < 0 ?
                "Could not select output device." : "Output device changed.");
        }
        if (hit(x,y,20,244,64)) audio_set_volume(volume > 10 ? volume - 10 : 0);
        if (hit(x,y,96,244,64)) audio_set_volume(volume < 90 ? volume + 10 : 100);
        if (hit(x,y,172,244,140)) {
            if (volume) { saved_volume = volume; audio_set_volume(0); }
            else audio_set_volume(saved_volume);
        }
    }
    request_redraw();
}
void settings_open(int initial_tab) {
    tab = initial_tab >= 0 && initial_tab < 7 ? initial_tab : 0;
    if (!window.title) {
        window = (Window){40, 50, 480, 390, "Settings", 1, 1, draw, key, mouse, 0};
    }
#ifdef BOARD_IPHONE3G
    if (touchui_active()) {
        mobile_layout = 1;
        window.x = 0;
        window.y = 0;
        window.w = SCREEN_WIDTH;
        window.h = SCREEN_HEIGHT;
        window.fullscreen = 1;
    } else {
        mobile_layout = 0;
        window.fullscreen = 0;
    }
#endif
    mode_count = video_native_resolution(&widths[5], &heights[5]) ? 6 : 5;
    if (mode >= mode_count) mode = 0;
    for (int i = 0; i < mode_count; i++) if (widths[i] == (uint32_t)SCREEN_WIDTH && heights[i] == (uint32_t)SCREEN_HEIGHT) mode = i;
    if (!busy) load_manual();
    refresh_wallpapers();
    if (tab == 3) load_time();
    if (wm_register_window(&window) < 0) return;
    wm_bring_to_front(&window); request_redraw();
}
void settings_poll(void) {
    if(!window.visible && !busy) clear_password();
    static uint64_t time_redraw;
    if (window.visible && tab == 3 && scheduler_clock() >= time_redraw) {
        time_redraw = scheduler_clock() + 1000000000ull; wm_invalidate_window(&window);
    }
    if (message_expires && scheduler_clock() >= message_expires) {
        message = "Nothing to report.";
        message_expires = 0;
        if (window.visible) wm_invalidate_window(&window);
    }
    static int last_status;
    int status = video_resolution_status();
    if (status != last_status) { last_status = status; if (window.visible) request_redraw(); }
}
