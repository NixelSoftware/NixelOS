#include "net/ntp.h"
#include "../system/services/audio/mixer.h"
#include "../system/services/audio/system_sound.h"
#include "types.h"
#include "users.h"
#include "../system/graphics/wm/cursor.h"
#include "drivers/display/font.h"
#include "keyboard.h"
#include "window.h"
#include "../system/graphics/wm/desktop.h"
#include "drivers/display.h"
#include "drivers/serial.h"
#include "drivers/floppy.h"
#include "drivers/power.h"
#include "drivers/acpi.h"
#include "drivers/ps2.h"
#include "drivers/nvme.h"
#include "drivers/ahci.h"
#include "drivers/usb/uhci.h"
#include "drivers/usb/ehci.h"
//#include "drivers/sb16_driver.h"
#include "arch/arch.h"
#include "fs.h" 
#include "os_api.h"
#include "task.h"
#include "scheduler.h"
#include "mutex.h"
#include "mm.h"
#include "syscall.h"
#include "hal/audio.h"
#ifdef BOARD_IPHONE3G
#include "s5l_battery.h"
#include "s5l_touch.h"
#endif
#if defined(BOARD_SMDK6410_CRUZ_FULL)
#include "s3c_touch.h"
volatile uint32_t cruz_main_stage;
volatile uint32_t cruz_desktop_stage;
volatile int32_t cruz_login_pid = -1;
#endif
#include "hal/usb.h"
#include "hal/net.h"
#include "hal/net_types.h"
#include "net/broadcom/b44.h"
#include "net/realtek/r8169.h"
#include "net/arp.h"
#include "net/icmp.h"
#include "net/ipv4.h"
#include "net/dhcp.h"
#include "net/udp.h"
#include "../system/graphics/dialog/dialog.h"
#include "../system/init/splash/startscreen.h"
#include "bootlog.h"
#include "../system/graphics/screenshot/screenshot.h"
#include "../system/shell/commands.h"
#include "../system/init/nixinit.h"
#include "../system/graphics/wm/wm.h"
#include "../apps/viewer/viewer.h"
#include "../system/graphics/terminal/terminal.h"
#include "../system/services/input/input.h"
#include "../system/services/servicemgr/servicemgr.h"
#include "../system/loader/app_loader.h"
#include "../system/graphics/session.h"
#include "../system/graphics/widgets.h"
#include "../system/graphics/installer/installer.h"
#ifdef NIXEL_ARM
#include "../system/graphics/wm/touchui.h"
#endif

static void term_print(const char* text);
void kernel_user_write(const char* text, uint32_t length);
static void api_put_pixel(int32_t x, int32_t y, uint32_t color);
static void api_move_cursor(int32_t x, int32_t y, uint8_t fast_update);
static void api_render_screen(void);
static uint8_t api_take_redraw_request(void);
static void api_capture_screenshot(void);
static void api_shell_set_output(shell_output_fn output);
static int api_shell_open_viewer(const char* filename);
static int api_launch_app(const char* name, const char* arguments);
static uint32_t api_get_ticks(void);
static uint8_t api_ipv4_send(uint32_t destination_ip, uint8_t protocol,
                             const uint8_t* payload, uint32_t length);
static uint8_t api_dns_resolve(const char* hostname, uint32_t* address);
extern void irq0_timer_handler(void);
extern void login_screen_task(void* arg);
extern void http_server_service(void* arg);

volatile uint32_t frame_timer = 0;
static uint8_t needs_redraw = 1;





static os_api_t kernel_api = {
    .graphics = {
        .fill_rect = display_fill_rect,
        .put_pixel = api_put_pixel,
        .draw_string = draw_string,
        .draw_button = graphics_draw_button,
        .render_screen = api_render_screen,
        .take_redraw_request = api_take_redraw_request,
        .capture_screenshot = api_capture_screenshot,
        .blit_rect = display_blit_rect,
        .blit_all = display_blit,
        .png_decode_and_resize = png_decode_and_resize,
        .png_render = png_render
    },
    .input = {
        .ps2_status = ps2_controller_status,
        .ps2_read_data = ps2_controller_read_data,
        .ps2_initialize_mouse = ps2_mouse_initialize,
        .poll_input = input_poll_event,
        .translate_scancode = kbd_scancode_to_ascii,
        .move_cursor = api_move_cursor
    },
    .fs = {
        .list = fs_list,
        .read = fs_read_file,
        .write = fs_write_file,
        .delete_file = fs_delete_file
    },
    .shell = {
        .term_print = term_print,
        .command_args = shell_command_args,
        .shell_set_output = api_shell_set_output,
        .shell_open_viewer = api_shell_open_viewer,
        .launch_app = api_launch_app
    },
    .network = {
        .get_device_info = sys_net_get_device_info,
        .net_poll = sys_net_poll,
        .get_ticks = api_get_ticks,
        .icmp_request_echo = icmp_request_echo,
        .icmp_set_echo_reply_handler = icmp_set_echo_reply_handler,
        .net_is_ready = sys_net_is_ready,
        .net_get_diagnostics = sys_net_get_diagnostics,
        .get_mac_address = sys_net_get_mac_address,
        .get_configuration = sys_net_get_configuration,
        .ipv4_send = api_ipv4_send,
        .ipv4_set_handler = ipv4_set_protocol_handler,
        .ipv4_get_local_ip = ipv4_get_local_ip,
        .dns_resolve = api_dns_resolve
    },
    .windows = {
        .register_window = wm_register_window,
        .unregister_window = wm_unregister_window,
        .show_info_dialog = show_info_dialog
    },
    .devices = {
        .floppy_init = floppy_init,
        .floppy_read = floppy_read_sectors,
        .floppy_write = floppy_write_sectors
    },
    .system = {
        .shutdown = power_shutdown,
        .reboot = power_reboot
    }
};

static void api_put_pixel(int32_t x, int32_t y, uint32_t color) {
    MUTEX_GUARD(kernel_mutex);
    display_put_pixel(x, y, color);
}

static void api_move_cursor(int32_t x, int32_t y, uint8_t fast_update) {
    wm_cursor_move(x, y, fast_update);
}

static void api_render_screen(void) {
    MUTEX_GUARD(kernel_mutex);
    wm_render_screen();
    needs_redraw = 0;
}

static uint8_t api_take_redraw_request(void) {
    MUTEX_GUARD(kernel_mutex);
    uint8_t pending = needs_redraw;
    needs_redraw = 0;
    return pending;
}

static void api_capture_screenshot(void) {
    debug_print("[KBD] Triggering Screenshot Capture via Function Key!\n");
    screenshot_capture();
}

static void api_shell_set_output(shell_output_fn output) {
    MUTEX_GUARD(kernel_mutex);
    if (current_task) current_task->shell_output = output;
}

static int api_shell_open_viewer(const char* filename) {
    if (!viewer_load_bmp(filename)) return 0;
    MUTEX_GUARD(kernel_mutex);
    if (wm_register_window(&viewer_window) < 0) return 0;
    viewer_window.visible = 1;
    wm_bring_to_front(&viewer_window);
    needs_redraw = 1;
    return 1;
}

static int api_launch_app(const char* name, const char* arguments) {
    MUTEX_GUARD(kernel_mutex);
    int result = app_loader_launch(&kernel_api, name, arguments);
    if (result == 0) needs_redraw = 1;
    return result;
}

static void term_print(const char* text) {
    uint32_t length = 0;
    while (text[length]) length++;
    kernel_user_write(text, length);
}

void kernel_user_write(const char* text, uint32_t length) {
    MUTEX_GUARD(kernel_mutex);
    if (!nixinit_has_wm() && current_task && current_task->shell_output) {
        char chunk[257];
        while (length) {
            uint32_t count = length < 256 ? length : 256;
            for (uint32_t i = 0; i < count; i++) chunk[i] = text[i];
            chunk[count] = 0;
            current_task->shell_output(chunk);
            text += count;
            length -= count;
        }
        return;
    }
    terminal_write(text, length); /* damages its own window */
}

static uint32_t api_get_ticks(void) {
    return frame_timer;
}

static uint8_t api_ipv4_send(uint32_t destination_ip, uint8_t protocol,
                             const uint8_t* payload, uint32_t length) {
    uint8_t sent = ipv4_send(destination_ip, protocol, payload, length);
    if (arch_current_address_space() != arch_kernel_address_space()) {
        debug_print("[APP NET] IPv4 send result: ");
        debug_hex(sent);
        debug_print(" destination: ");
        debug_hex(destination_ip);
        debug_print(" local: ");
        debug_hex(ipv4_get_local_ip());
        debug_print(" protocol: ");
        debug_hex(protocol);
        debug_print("\n");
    }
    return sent;
}

static uint8_t api_dns_resolve(const char* hostname, uint32_t* address) {
    uint8_t resolved = dns_resolve(hostname, address);
    if (arch_current_address_space() != arch_kernel_address_space()) {
        debug_print("[APP NET] DNS result for ");
        debug_print(hostname);
        debug_print(": ");
        debug_hex(resolved);
        if (resolved && address) {
            debug_print(" address: ");
            debug_hex(*address);
        }
        debug_print("\n");
    }
    return resolved;
}

static int kernel_verbose;

static void nixinit_show_status(const char* text, int percent) {
    if (kernel_verbose) {
        if (text) { debug_print("[BOOT] "); debug_print(text); debug_print("\n"); }
        return;
    }
    startscreen_show(text, percent);
}

static void kernel_init_interrupts(void) {
    debug_print("[INIT] GDT/TSS init...\n");
    arch_init();
    debug_print("[INIT] IDT init...\n");
    arch_trap_init();
}

static void kernel_init_timer(void) {
    debug_print("[INIT] PIT init...\n");
    arch_timer_init(100);
}

static void kernel_init_acpi(void) {
    debug_print("[INIT] ACPI init...\n");
    acpi_init();
}

static void network_boot_progress(const char* status) {
    nixinit_show_status(status, 25);
}

static void kernel_init_network_device(void) {
    b44_set_init_progress(network_boot_progress);
    r8169_set_init_progress(network_boot_progress);
    debug_print("[INIT] Net init...\n");
    uint8_t initialized = sys_net_init(0);
    b44_set_init_progress(0);
    r8169_set_init_progress(0);
    debug_print("[INIT] Net init returned: ");
    debug_hex(initialized);
    debug_print("\n");
}

static void kernel_init_network_stack(void) {
    debug_print("[INIT] Net stack init entered.\n");
    sys_net_initialize_stack();
    debug_print("[INIT] Net stack init returned.\n");
}

static void kernel_mount_filesystem(void) {
    debug_print("[INIT] AHCI init...\n");
    ahci_init();
    debug_print("[INIT] NVMe init...\n");
    nvme_init();
    debug_print("[INIT] FS init...\n");
    usb_poll(); /* Enumerate boot media before the root filesystem probe. */
    fs_init();
    if (!users_init()) {
        debug_print("[ACCOUNTS] Cannot initialize account database; stopping.\n");
        __builtin_trap();
    }
    debug_print("[ACCOUNTS] Persistent account database ready.\n");
    time_init();
}

static void kernel_initialize_tasking(void) {
    debug_print("[INIT] Tasking init...\n");
    tasking_init();
}

static void kernel_mark_redraw(void) {
    MUTEX_GUARD(kernel_mutex);
    needs_redraw = 1;
}

static void kernel_initialize_system_apps(void) {
    debug_print("[INIT] Windows+Apps init...\n");
    debug_subsystem_print("[INIT] api_put_pixel code address: ");
    debug_subsystem_hex((uint32_t)api_put_pixel);
    debug_subsystem_print("\n[INIT] kernel API put_pixel field: ");
    debug_subsystem_hex((uint32_t)kernel_api.graphics.put_pixel);
    debug_subsystem_print("\n");
    if (nixinit_has_wm()) system_graphics_initialize(&kernel_api, kernel_mark_redraw);
    else shell_initialize(&kernel_api);
}

static void kernel_initialize_input(void) {
    debug_print("[INIT] PS/2 Mouse init...\n");
    desktop_trace_api("before input init");
    debug_subsystem_print("[INIT] put_pixel before input init: ");
    debug_subsystem_hex((uint32_t)kernel_api.graphics.put_pixel);
    debug_subsystem_print("\n");
    input_initialize(&kernel_api);
    keyboard_load_system();
    desktop_trace_api("after input init");
    debug_subsystem_print("[INIT] put_pixel after input init: ");
    debug_subsystem_hex((uint32_t)kernel_api.graphics.put_pixel);
    debug_subsystem_print("\n");
}

static void kernel_finish_boot(void) {
    desktop_trace_api("before startscreen_stop");
    if (kernel_verbose) {
        debug_set_char_sink(0);
        bootlog_end();
        display_clear(COLOR_DESKTOP);
    } else {
        startscreen_stop();
    }
    desktop_trace_api("after startscreen_stop");
    debug_subsystem_print("[INIT] Display backbuffer address: ");
    debug_subsystem_hex((uint32_t)display_get_backbuffer());
    debug_subsystem_print("\n");
    debug_print("[INIT] Drawing to display...\n");
    if (nixinit_has_wm()) {
        /* Boot output still covers the backbuffer: repaint all of it. */
        request_redraw();
        wm_render_screen();
    }
    debug_subsystem_print("[INIT] Display drawing returned.\n");
    needs_redraw = 0;
    debug_print("[INIT] Enable interrupt...\n");
    arch_irq_enable();


}

static void kernel_start_services(void) {
#ifndef NIXEL_ARM
    if (installer_mode_enabled()) return;
#endif
    servicemgr_initialize(&kernel_api);
}

static void network_service(void* arg) {
    (void)arg;
    /* DHCP polls the adapter and sleeps between replies once scheduled, so
     * lease acquisition can run alongside login and the other services. */
    sys_net_configure_address();
    for (;;) { sys_net_poll(); ntp_poll(); sys_net_wait(); }
}
static void audio_task(void* arg) {
    (void)arg;
    for (;;) { system_sound_poll(); audio_mixer_service(); task_sleep_ms(2);
    }
}
static void usb_service(void* arg) {
    (void)arg;
    for (;;) {
        usb_poll();
        task_sleep_ms(10);
    }
}
static void cleanup_service(void* arg) {
    (void)arg;
    for (;;) { app_loader_collect(); task_sleep_ms(20); }
}

#if defined(BOARD_SMDK6410_CRUZ_FULL)
static void cruz_touch_service(void* arg) {
    (void)arg;
    for (;;) {
        s3c_touch_poll();
        task_sleep_ms(10);
    }
}
#endif

#ifdef BOARD_IPHONE3G
static void battery_service(void* arg) {
    (void)arg;
    for (;;) {
        s5l_battery_refresh();
        task_sleep_ms(30000);
    }
}

static void touch_service(void* arg) {
    (void)arg;
    for (;;) {
        s5l_touch_poll();
        task_sleep_ms(2);
    }
}
#endif

void desktop_service(void* arg) {
    (void)arg;
#if defined(BOARD_SMDK6410_CRUZ_FULL)
    cruz_desktop_stage = 1;
#endif
    /* The display manager authenticates this task's inherited session user. */
    if (!user_can_logon(user_by_id(current_task->uid))) {
        debug_print("[WM] Refusing unauthenticated session identity\n");
#if defined(BOARD_SMDK6410_CRUZ_FULL)
        cruz_desktop_stage = 90;
#endif
        task_exit();
    }
#if defined(BOARD_SMDK6410_CRUZ_FULL)
    cruz_desktop_stage = 2;
#endif
    /* Rebind home paths after authentication; early graphics init runs as root. */
    desktop_init(&kernel_api);
#if defined(BOARD_SMDK6410_CRUZ_FULL)
    cruz_desktop_stage = 3;
#endif
#ifndef NIXEL_ARM
    if (installer_mode_enabled()) {
        if (!installer_open()) debug_print("[WM] Cannot create installer window\n");
    } else if (terminal_launch() < 0) debug_print("[WM] Cannot create initial terminal\n");
#else
    if (!touchui_active() && terminal_launch() < 0)
        debug_print("[WM] Cannot create initial terminal\n");
#endif
    uint8_t desktop_ready = 0;
#if defined(BOARD_SMDK6410_CRUZ_FULL)
    cruz_desktop_stage = 4;
#endif
    for (;;) {
#if STARTUP_PROFILE == 1
        startup_trace_poll(1);
        os_input_event_t event;
        for (unsigned budget=16; budget && input_poll_event(&event); budget--) { }
        startup_trace_poll(0);
#elif STARTUP_PROFILE == 3
        /* Idle heartbeat has the same sleep/wake cadence as the input loop. */
        startup_trace_poll(1);
        startup_trace_poll(0);
#else
        wm_poll();
#endif
        if (!desktop_ready) {
            /* Let the first desktop frame and its shell task settle before
             * starting DMA playback; boot-time work must not compete with it. */
            task_sleep_ms(20);
            system_sound_start();
            desktop_ready = 1;
        }
        task_sleep_ms(2);
    }
}

/* Boot flags handed over by the loader (src/boot/boot_stage2.asm). */
#define BOOT_FLAG_DEBUG   0x1u
#define BOOT_FLAG_VERBOSE 0x2u

void kernel_main(const arch_boot_info_t* boot) {
    arch_irq_disable();

    paging_init(boot);

    startup_trace_init();
    /* The serial debug port is enabled only when "-debug" is passed at boot. */
    if (boot->flags & BOOT_FLAG_DEBUG) {
        serial_init();
    }
    debug_print("\n=== SYSTEM BOOTING ===\n");
    debug_print("[VBE] LFB Address: "); debug_hex(boot->fb_addr); debug_print("\n");
    debug_print("[VBE] BPP: ");         debug_hex(boot->fb_bpp);  debug_print("\n");
    debug_print("[VBE] Pitch: ");       debug_hex(boot->fb_pitch); debug_print("\n");

    debug_print("[INIT] Display init...\n");

    uint32_t width = boot->fb_width, height = boot->fb_height;
#ifdef BOARD_IPHONE3G
    if (width >= 320 && width <= SCREEN_MAX_WIDTH &&
        height >= 240 && height <= SCREEN_MAX_HEIGHT) {
#else
    if (width >= 640 && width <= SCREEN_MAX_WIDTH &&
        height >= 480 && height <= SCREEN_MAX_HEIGHT) {
#endif
        screen_width = width;
        screen_height = height;
    }
    display_init(boot->fb_addr, boot->fb_bpp, boot->fb_pitch);


    if (boot->flags & BOOT_FLAG_VERBOSE) {
        kernel_verbose = 1;
        bootlog_begin();
        debug_set_char_sink(bootlog_putc);
        debug_print("[INIT] Verbose boot log enabled.\n");
    }

    nixinit_services_t init_services = {
        .show_status = nixinit_show_status,
        .initialize_interrupts = kernel_init_interrupts,
        .initialize_timer = kernel_init_timer,
        .initialize_acpi = kernel_init_acpi,
        .initialize_network_device = kernel_init_network_device,
        .initialize_network_stack = kernel_init_network_stack,
        .mount_filesystem = kernel_mount_filesystem,
        .initialize_tasking = kernel_initialize_tasking,
        .initialize_system_apps = kernel_initialize_system_apps,
        .initialize_input = kernel_initialize_input,
        .finish_boot = kernel_finish_boot,
        .start_services = kernel_start_services
    };
    audio_hal_init();
    usb_hal_init();
    usb_hal_register(ehci_get_ops());
    usb_hal_register(uhci_get_ops());
    nixinit_start(&init_services);

    #if defined(ENABLE_OOBE) && ENABLE_OOBE == 1
    char oobe_check[1];
    if (nixinit_has_wm() && fs_read_file("/var/lib/nixel/oobe.done", (uint8_t*)oobe_check, 1) < 0) {
        debug_print("[OOBE] First boot detected. Launching setup wizard...\n");
        api_launch_app("oobe.bin", "");
    }
    #endif
    
    /* Every service has its own schedulable context. Only the idle task halts;
     * ready applications never wait behind an unconditional HLT in the WM. */
#if STARTUP_PROFILE == 0 || STARTUP_PROFILE == 2
    if (task_create_with_request(network_service, 0, "network", -2, SCHED_INTERACTIVE_REQUEST_NS) < 0 ||
#if STARTUP_PROFILE == 0
        task_create_nice(audio_task, 0, "audio", -4) < 0 ||
#endif
        task_create_nice(cleanup_service, 0, "reaper", 5) < 0 ||
        task_create_nice(usb_service, 0, "usb", 2) < 0 ||
#ifdef BOARD_IPHONE3G
        task_create_nice(battery_service, 0, "battery", 3) < 0 ||
        task_create_nice(touch_service, 0, "touch", 1) < 0 ||
#endif
#if defined(BOARD_SMDK6410_CRUZ_FULL)
        task_create_nice(cruz_touch_service, 0, "touch", 1) < 0 ||
#endif
        display_start_async() < 0 || serial_start_async() < 0) {
#else
    if (serial_start_async() < 0) {
#endif
        debug_print("[INIT] Cannot allocate service tasks\n");
        arch_halt_forever();
    }
#if defined(BOARD_SMDK6410_CRUZ_FULL)
    cruz_main_stage = 1;
#endif
    int login_pid = task_create(nixinit_session_task, 0, "login");
#if defined(BOARD_SMDK6410_CRUZ_FULL)
    cruz_login_pid = login_pid;
    cruz_main_stage = 2;
#endif
    if (login_pid < 0) __builtin_trap();
    scheduler_start();
#if defined(BOARD_SMDK6410_CRUZ_FULL)
    cruz_main_stage = 3;
#endif
    debug_print("[INIT] EEVDF scheduler started: 1000 Hz, independent services\n");
    task_wait(login_pid);
#if defined(BOARD_SMDK6410_CRUZ_FULL)
    cruz_main_stage = 4;
#endif
    for (;;) task_sleep_ms(1000);
}

os_api_t* kernel_get_api(void) { return &kernel_api; }
