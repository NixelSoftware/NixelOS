#include "nixinit.h"
#include "../utf8.h"
#include "../../kernel/drivers/serial.h"
#include "../graphics/wm/desktop.h"
#include "../graphics/installer/installer.h"
#include "../i18n/i18n.h"

#include "../../kernel/fs.h"
#include "../../kernel/task.h"
#include "../../kernel/users.h"
#include "../../kernel/keyboard.h"
#include "../../kernel/drivers/display.h"
#include "../../kernel/drivers/display/font.h"
#include "../../kernel/window.h"
#include "../../kernel/mutex.h"
#include "../services/input/input.h"
#include "../shell/commands.h"

extern void login_screen_task(void* arg);
extern void desktop_service(void* arg);
static int have_wm, have_dm;
static int console_x, console_y;

/* Manifests identify packaged, kernel-resident components, not executables. */
static int component_installed(const char* path, const char* expected) {
    char data[32];
    int size = fs_read_file(path, (uint8_t*)data, sizeof(data));
    int i = 0;
    while (expected[i]) {
        if (i >= size || data[i] != expected[i]) return 0;
        i++;
    }
    return size == i;
}

int nixinit_has_wm(void) { return have_wm; }

static void console_clear(void) {
    MUTEX_GUARD(kernel_mutex);
    display_clear(0);
    console_x = console_y = 8;
    display_blit();
}

static void console_print(const char* text) {
    MUTEX_GUARD(kernel_mutex);
    while (*text) {
        char c = *text++;
        if (utf8_is_continuation((unsigned char)c)) continue;
        if (c == '\n') { console_x = 8; console_y += 16; }
        else if (c == '\b') {
            if (console_x > 8) console_x -= 8;
            display_fill_rect(console_x, console_y, 8, 16, 0);
        } else if (c >= 32 && c != 127) {
            uint32_t cp = (unsigned char)c;
            if (cp >= 0xC0) {
                unsigned extra = cp >= 0xF0 ? 3 : cp >= 0xE0 ? 2 : 1;
                cp &= 0x3Fu >> extra;
                for (unsigned k = 0; k < extra && utf8_is_continuation((unsigned char)*text); k++)
                    cp = (cp << 6) | ((unsigned char)*text++ & 0x3F);
            } else if (cp >= 0x80) cp = '?';
            draw_char(console_x, console_y, cp, 0xffffff, 1, 0);
            console_x += 8;
        }
        if (console_x + 8 > SCREEN_WIDTH) { console_x = 8; console_y += 16; }
        if (console_y + 16 > SCREEN_HEIGHT) {
            display_clear(0);
            console_x = console_y = 8;
        }
    }
    display_blit();
}

static int console_readline(char* line, unsigned capacity, int secret) {
    unsigned length = 0;
    for (;;) {
        os_input_event_t event;
        if (!input_poll_event(&event)) { task_sleep_ms(10); continue; }
        if (event.type != OS_INPUT_KEY || !event.scancode) continue;
        uint32_t key = kbd_scancode_to_ascii(event.scancode);
        char c = key < 128 ? (char)key : 0;
        if (c == 3) {
            line[0] = 0;
            console_print("^C\n");
            return 0;
        }
        if (c == '\n' || c == '\r') break;
        if (c == '\b' && length) {
            unsigned removed = utf8_last_length(line, (unsigned)length);
            length -= (int)removed;
            if (!secret) console_print("\b");
        } else if (key >= 32 && key != 127) {
            char encoded[5];
            unsigned encoded_length = utf8_encode(key, encoded);
            if (encoded_length && length + encoded_length < capacity) {
                for (unsigned b = 0; b < encoded_length; b++) line[length++] = encoded[b];
                if (!secret) { encoded[encoded_length] = 0; console_print(encoded); }
            }
        }
    }
    line[length] = 0;
    console_print("\n");
    return 1;
}

static int console_read_reply(char* line, uint32_t capacity) {
    return console_readline(line, capacity, 0);
}

#if defined(BOARD_SMDK6410_CRUZ_FULL)
volatile uint32_t cruz_session_stage;
#endif

void nixinit_session_task(void* arg) {
    i18n_load();
#if defined(BOARD_SMDK6410_CRUZ_FULL)
    cruz_session_stage = 1;
#endif
#if defined(BOARD_IPHONE3G) || defined(BOARD_SMDK6410_CRUZ_FULL)
    if (have_wm) {
#if defined(BOARD_SMDK6410_CRUZ_FULL)
        cruz_session_stage = 3;
#endif
        current_task->uid = 0;
        current_task->gid = 0;
        const char* home = "/root";
        unsigned i = 0;
        do { current_task->cwd[i] = home[i]; } while (home[i++]);
        debug_print("[NIXINIT] Auto-login root, starting desktop\n");
        desktop_service(arg);
        return;
    }
#endif
#ifdef NIXEL_ARM
    if (have_wm && screen_width > 0 && screen_width <= 512) {
        current_task->uid = 0;
        current_task->gid = 0;
        const char* home = "/root";
        unsigned i = 0;
        do { current_task->cwd[i] = home[i]; } while (home[i++]);
        debug_print("[NIXINIT] Auto-login root, starting touch home\n");
        desktop_service(arg);
        return;
    }
#endif
    if (have_wm && have_dm) {
#if defined(BOARD_SMDK6410_CRUZ_FULL)
        cruz_session_stage = 4;
#endif
#ifndef NIXEL_ARM
        if (installer_mode_enabled()) {
            current_task->uid = 0;
            current_task->gid = 0;
            const char* home = "/root";
            unsigned i = 0;
            do { current_task->cwd[i] = home[i]; } while (home[i++]);
            debug_print("[NIXINIT] Installer image, auto-login root\n");
            desktop_service(arg);
            return;
        }
#endif
        debug_print("[NIXINIT] Starting display manager\n");
        login_screen_task(arg);
        return;
    }
#if defined(BOARD_SMDK6410_CRUZ_FULL)
    cruz_session_stage = 5;
#endif
    debug_print("[NIXINIT] Starting text login\n");
    current_task->shell_output = console_print;
    console_clear();
    console_print("NixelOS systemshell\n");
    for (;;) {
        char name[64], password[64];
        console_print("login: ");
        console_readline(name, sizeof(name), 0);
        console_print("Password: ");
        console_readline(password, sizeof(password), 1);
        int authenticated = user_authenticate(name, password);
        for (unsigned i = 0; i < sizeof(password); i++)
            ((volatile char*)password)[i] = 0;
        if (!authenticated) { console_print("Login incorrect.\n"); continue; }
        const user_t* user = user_by_name(name);
        current_task->uid = user->uid;
        current_task->gid = user->gid;
        const char* home = user_home();
        unsigned i = 0;
        do { current_task->cwd[i] = home[i]; } while (home[i++]);
        break;
    }
    if (have_wm) {
        debug_print("[NIXINIT] Text login authenticated; starting WM\n");
        desktop_service(arg);
        return;
    }
    debug_print("[NIXINIT] Text login authenticated; starting systemshell\n");
    for (;;) {
        char command[256];
        console_print(user_by_id(current_task->uid)->name);
        console_print(" $ ");
        if (console_readline(command, sizeof(command), 0))
            shell_execute_command(command, console_print, console_clear, console_read_reply);
    }
}

static void trace_step(const char* step) {
    debug_subsystem_print("[BOOT TRACE] ");
    debug_subsystem_print(step);
    debug_subsystem_print("\n");
}

void nixinit_start(const nixinit_services_t* services) {
    if (!services) return;
    trace_step("nixinit_start entered");
    if (services->show_status) services->show_status("Starting Desktop...", 100);
    if (services->show_status) services->show_status("Initializing IDT...", 5);
    trace_step("before IDT init");
    if (services->initialize_interrupts) services->initialize_interrupts();
    trace_step("after IDT init");
    if (services->show_status) services->show_status("Configuring PIT...", 15);
    trace_step("before PIT init");
    if (services->initialize_timer) services->initialize_timer();
    trace_step("after PIT init");
    if (services->show_status) services->show_status("Initializing ACPI...", 20);
    trace_step("before ACPI init");
    if (services->initialize_acpi) services->initialize_acpi();
    trace_step("after ACPI init");
    if (services->show_status) services->show_status("Detecting Network Adapter...", 25);
    trace_step("before network device init");
    if (services->initialize_network_device) services->initialize_network_device();
    trace_step("after network device init");
    if (services->show_status) services->show_status("Initializing Network Stack...", 35);
    trace_step("before network stack init");
    if (services->initialize_network_stack) services->initialize_network_stack();
    trace_step("after network stack init");
    if (services->show_status) services->show_status("Mounting ext4 Filesystem...", 65);
    trace_step("before filesystem mount");
    if (services->mount_filesystem) services->mount_filesystem();
    trace_step("after filesystem mount");
    have_wm = component_installed("/usr/lib/nixel/wm.component", "nixel-wm-v1\n");
    have_dm = component_installed("/usr/lib/nixel/dm.component", "nixel-dm-v1\n");
    if (services->show_status) services->show_status("Initializing Tasking...", 75);
    trace_step("before tasking init");
    if (services->initialize_tasking) services->initialize_tasking();
    trace_step("after tasking init");
    if (services->show_status) services->show_status("Loading Built-in Applications...", 85);
    trace_step("before system apps init");
    if (services->initialize_system_apps) services->initialize_system_apps();
    desktop_trace_api("after system apps init");
    trace_step("after system apps init");
    desktop_trace_api("before 95% splash update");
    if (services->show_status) services->show_status("Initializing PS/2 Mouse...", 95);
    desktop_trace_api("after 95% splash update");
    trace_step("before input init");
    if (services->initialize_input) services->initialize_input();
    trace_step("after input init");
    trace_step("before finish_boot");
    if (services->finish_boot) services->finish_boot();
    trace_step("after finish_boot");
    if (services->start_services) services->start_services();
    trace_step("after start_services");
}
