#include "../../include/os_version.h"
#include "../../kernel/mutex.h"
#include "commands.h"
#include "../../kernel/users.h"
#include "../../kernel/fs.h"
#include "../../kernel/drivers/serial.h"
#include "../../kernel/hal/usb.h"
#include "../../kernel/hal/wifi.h"
#include "network_commands.h"
#include "wifi_commands.h"
#include "service_commands.h"
#include "../loader/app_loader.h"
#include "../graphics/terminal/terminal.h"
#include "../../kernel/hal/video.h"
#include "../../kernel/keyboard.h"

static os_api_t* shell_api;
#define shell_output (current_task->shell_output)
#define shell_clear (current_task->shell_clear)
#define SHELL_ARGUMENT_MAX 256
#define shell_args (current_task->command_args)

/* Each terminal owns a queue and shell task; no command state is shared. */
typedef struct {
    terminal_t* terminal;
    task_t* task;
    char command[SHELL_ARGUMENT_MAX];
    char cwd[FS_MAX_PATH];
    shell_output_fn output;
    shell_clear_fn clear;
    uint16_t uid, gid;
    uint8_t allocated, pending, active, closing;
} shell_session_t;
static shell_session_t sessions[TERMINAL_MAX_INSTANCES];
static shell_session_t* session_for(terminal_t* terminal) {
    for (int i = 0; i < TERMINAL_MAX_INSTANCES; i++)
        if (sessions[i].allocated && sessions[i].terminal == terminal) return &sessions[i];
    return 0;
}

static void copy_text(char* out, const char* in, unsigned capacity) {
    unsigned i = 0;
    while (in[i] && i + 1 < capacity) { out[i] = in[i]; i++; }
    out[i] = 0;
}
static int equal(const char* a, const char* b) {
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}
static shell_session_t* active_session(void) {
    return current_task ? session_for(current_task->terminal) : 0;
}
/* Recursively delete a directory tree (the root itself is emptied, not removed). */
static int rm_tree(const char* dir, int depth) {
    char names[FS_MAX_FILES][FS_MAX_FILENAME]; uint8_t types[FS_MAX_FILES];
    int count = fs_list_dir_types(dir, names, types), ok = 1;
    unsigned base = 0; while (dir[base]) base++;
    for (int i = 0; i < count; i++) {
        char child[FS_MAX_PATH]; unsigned n = base, j = 0;
        if (n + 1 + FS_MAX_FILENAME >= FS_MAX_PATH) { ok = 0; continue; }
        for (unsigned k = 0; k < n; k++) child[k] = dir[k];
        if (n && child[n - 1] != '/') child[n++] = '/';
        while (names[i][j]) child[n++] = names[i][j++];
        child[n] = 0;
        if (types[i] & FS_ATTR_DIRECTORY) { if (!rm_tree(child, depth + 1)) ok = 0; }
        else if (!fs_delete_file(child)) ok = 0;
    }
    return ok && (equal(dir, "/") || fs_rmdir(dir));
}
/* Resolve relative paths and dot segments, requiring exact directory-entry
 * spelling. Applications inherit this shell task's working directory. */
static int resolve_path(const char* input, char out[FS_MAX_PATH], int create) {
    shell_session_t* session = active_session();
    copy_text(out, input[0] == '/' ? "/" : session ? session->cwd : "/", FS_MAX_PATH);
    if (!out[0]) copy_text(out, "/", FS_MAX_PATH);
    unsigned length = 0; while (out[length]) length++;
    const char* scan = input;
    while (*scan) {
        while (*scan == '/') scan++;
        if (!*scan) break;
        char part[FS_MAX_FILENAME]; unsigned n = 0;
        while (*scan && *scan != '/') {
            if (n + 1 >= sizeof(part)) return 0;
            part[n++] = *scan++;
        }
        part[n] = 0;
        if (equal(part, ".")) continue;
        if (equal(part, "..")) {
            while (length > 1 && out[length-1] != '/') length--;
            if (length > 1) length--;
            out[length] = 0; continue;
        }
        char names[FS_MAX_FILES][FS_MAX_FILENAME];
        int count = fs_list_dir(out, names), found = 0;
        for (int i = 0; i < count; i++) if (equal(part, names[i])) { found = 1; break; }
        const char* rest = scan; while (*rest == '/') rest++;
        if (!found && (!create || *rest)) return 0;
        /* Refuse a differently-cased alias when creating a file. */
        if (!found && create) {
            for (unsigned i = 0; i < n; i++)
                if (part[i] < ' ' || part[i] == ':' || part[i] == '*' || part[i] == '?') return 0;
            char candidate[FS_MAX_PATH];
            copy_text(candidate, out, sizeof(candidate)); unsigned k = length;
            if (k > 1) candidate[k++] = '/';
            if (k + n >= sizeof(candidate)) return 0;
            copy_text(candidate+k, part, sizeof(candidate)-k);
            fs_stat_t st; if (fs_stat(candidate, &st)) return 0;
        }
        if (length + n + 1 >= FS_MAX_PATH) return 0;
        if (length > 1) out[length++] = '/';
        copy_text(out+length, part, FS_MAX_PATH-length); length += n;
        if ((*rest || *scan == '/') && !fs_is_directory(out)) return 0;
    }
    return 1;
}

static int resolve_command(const char* name, char path[FS_MAX_PATH]) {
    const char* directories[] = {"", "/usr/bin/", "/usr/sbin/"};
    const char* extensions[] = {"", ".bin", ".BIN"};
#ifdef NIXEL_ARM
    const char* arm_extensions[] = {"_arm.bin", "_ARM.BIN"};
#endif
    char candidate[FS_MAX_PATH];
    unsigned length = 0;
    unsigned directory_count = user_uid() == USER_ROOT ? 3 : 2;
    while (name[length]) {
        if (name[length] == '/') directory_count = 1;
        length++;
    }
    for (unsigned dir = 0; dir < directory_count; dir++) {
        unsigned prefix = 0;
        while (directories[dir][prefix]) prefix++;
#ifdef NIXEL_ARM
        for (unsigned ext = 0; ext < 2; ext++) {
            unsigned suffix = 8;
            if (prefix + length + suffix >= sizeof(candidate)) continue;
            copy_text(candidate, directories[dir], sizeof(candidate));
            copy_text(candidate + prefix, name, sizeof(candidate) - prefix);
            copy_text(candidate + prefix + length, arm_extensions[ext],
                      sizeof(candidate) - prefix - length);
            if (resolve_path(candidate, path, 0)) return 1;
        }
#endif
        for (unsigned ext = 0; ext < 3; ext++) {
            if (prefix + length + (ext ? 4 : 0) >= sizeof(candidate)) continue;
            copy_text(candidate, directories[dir], sizeof(candidate));
            copy_text(candidate + prefix, name, sizeof(candidate) - prefix);
            copy_text(candidate + prefix + length, extensions[ext],
                      sizeof(candidate) - prefix - length);
            if (resolve_path(candidate, path, 0)) return 1;
        }
    }
    return 0;
}

void shell_format_prompt(terminal_t* terminal, char* out, unsigned capacity) {
    shell_session_t* session = session_for(terminal);
    uint16_t uid = session ? session->uid : USER_REGULAR;
    if (session && session->task) uid = session->task->uid;
    const user_t* user = user_by_id(uid);
    const char* cwd = session && session->cwd[0] ? session->cwd : "/";
    unsigned length = 0; while (cwd[length]) length++;
    /* Keep the directory tail and prompt marker visible for deep paths. */
    if (length > 64) cwd += length - 64;
    const char* marker = user && user->uid == USER_ROOT ? " # " : " > ";
    const char* parts[] = {user ? user->name : "unknown", "@nixel ", cwd, marker};
    unsigned n = 0;
    for (unsigned p = 0; p < 4; p++) for (unsigned i = 0; parts[p][i] && n+1 < capacity; i++) out[n++] = parts[p][i];
    if (capacity) out[n] = 0;
}

static void print(const char* text) {
    if (shell_output) shell_output(text);
}

static int has_prefix(const char* text, const char* prefix) {
    while (*prefix) {
        if (*text++ != *prefix++) return 0;
    }
    return 1;
}

static void print_hex_u16(uint16_t val) {
    const char hex_chars[] = "0123456789ABCDEF";
    char out[7] = "0x0000";
    for (int i = 3; i >= 0; i--) {
        out[2 + (3 - i)] = hex_chars[(val >> (i * 4)) & 0x0F];
    }
    print(out);
}

static void print_u32(uint32_t value) {
    char digits[11];
    int count = 0;
    if (value == 0) {
        print("0");
        return;
    }
    while (value != 0) {
        digits[count++] = (char)('0' + value % 10);
        value /= 10;
    }
    while (count > 0) {
        char digit[2] = { digits[--count], '\0' };
        print(digit);
    }
}

/* PCI class discovery is independent of driver support. Class 02/80 is
 * commonly Wi-Fi, but is formally "other network controller"; keep that
 * distinction visible when no driver can identify the radio. */
static void print_wifi_device(void) {
    wifi_status_t wifi;
    sys_wifi_get_status(&wifi);
    const b43_info_t* adapter = &wifi.adapter;
    const iwlegacy_info_t* intel = &wifi.intel;
    unsigned found = 0;
    for (uint32_t i = 0; i < pci_device_count(); i++) {
        const pci_device_t* dev = pci_device_at(i);
        if (!dev || !((dev->class_code == 0x02 && dev->subclass == 0x80) ||
                      (dev->class_code == 0x0D && dev->subclass == 0x20))) continue;
        found++;
        int matched = adapter->vendor && adapter->vendor == dev->vendor_id &&
            adapter->device == dev->device_id && adapter->pci_bus == dev->bus &&
            adapter->pci_slot == dev->slot && adapter->pci_function == dev->function;
        int intel_matched = intel->vendor && intel->vendor == dev->vendor_id &&
            intel->device == dev->device_id && intel->pci_bus == dev->bus &&
            intel->pci_slot == dev->slot && intel->pci_function == dev->function;
        print(matched || intel_matched || dev->class_code == 0x0D ? "PCI Wi-Fi Device:" :
              "PCI Wireless / Other Network Controller:");
        print("\n  Vendor: "); print_hex_u16(dev->vendor_id);
        print("\n  Device: "); print_hex_u16(dev->device_id);
        print("\n  PCI bus/slot/function: "); print_u32(dev->bus);
        print("/"); print_u32(dev->slot); print("/"); print_u32(dev->function);
        print("\n  Revision: "); print_hex_u16(dev->revision);
        print("\n  Class: "); print_hex_u16((uint16_t)dev->class_code << 8 | dev->subclass);
        print("\n  Driver: ");
        if (intel_matched) {
            print("iwl3945 / iwlegacy (incomplete)");
            print("\n  Name: Intel PRO/Wireless "); print(intel->bg_only ? "3945BG" : "3945ABG");
            print("\n  Subsystem device: "); print_hex_u16(intel->subsystem_device);
            print("\n");
            continue;
        }
        if (!matched) {
            print("No matching Wi-Fi driver\n");
            continue;
        }
        print(adapter->state == B43_LEGACY ? "b43legacy (not ported)" : "b43 (incomplete)");
        if (adapter->chip) {
            print("\n  Chip:   "); print_hex_u16(adapter->chip);
        }
        if (adapter->state == B43_CORE_FOUND || adapter->state == B43_LEGACY) {
            print("\n  Core index:    "); print_u32(adapter->core_index);
            print("\n  Core revision: "); print_u32(adapter->core_revision);
        }
        print("\n");
    }
    if (!found) print("No PCI Wi-Fi or other network controller found.\n");
}

const char* shell_command_args(void) {
    return shell_args;
}

/* gpudiag [run|save]: serial-free Intel GPU diagnostics, printed on screen.
 * 'run' exercises the command streamer, which can hang a machine; a progress
 * bar of cells is painted along the bottom of the screen (last lit cell = last
 * step). No disk I/O happens unless you ask: 'gpudiag save' writes the most
 * recent report to /gpu-diag.txt. */
static int gpu_diag_command(const char* command) {
    if (!has_prefix(command,"gpudiag") || (command[7] && command[7]!=' ')) return 0;
    const char* arg=command+7;
    while (*arg==' ') arg++;
    int run=has_prefix(arg,"run") && (!arg[3] || arg[3]==' ');
    int save=has_prefix(arg,"save") && (!arg[4] || arg[4]==' ');
    if (*arg && !run && !save) { print("Usage: gpudiag [run|save]\n"); return 1; }
    if (user_uid()!=USER_ROOT) { print("gpudiag: permission denied; use sudo gpudiag.\n"); return 1; }
    if (save) {
        const char* text=video_gpu_diagnose(-1);
        uint32_t length=0; while (text[length]) length++;
        print("Saving /gpu-diag.txt ...\n");
        print(fs_write_file("/gpu-diag.txt",(const uint8_t*)text,length)<0 ?
              "gpudiag: could not save /gpu-diag.txt\n" : "Saved /gpu-diag.txt\n");
        return 1;
    }
    if (run) print("Running engine test. If the screen freezes, note the last lit cell at the bottom.\n");
    print(video_gpu_diagnose(run));
    print("gpudiag finished.\n");
    return 1;
}
static int serial_output_command(const char* command) {
    if (!has_prefix(command,"srout") || (command[5] && command[5]!=' ')) return 0;
    const char* arg=command+5;
    while (*arg==' ') arg++;
    unsigned port=0, digits=0;
    while (*arg>='0' && *arg<='9') {
        /* Bound the value before multiplying, including arbitrarily long input. */
        if (port>6553 || (port==6553 && *arg>'5')) {
            print("srout: invalid port number.\n"); return 1;
        }
        port=port*10+(*arg++-'0'); digits++;
    }
    if (*arg && *arg!=' ') { print("Usage: srout <port> [text-filter]\n"); return 1; }
    while (*arg==' ') arg++;
    if (!digits) { print("Usage: srout <port> [text-filter] (0 = first UART)\n"); return 1; }
    const char* filter=arg;
    if (user_uid()!=USER_ROOT) { print("srout: permission denied; use sudo srout <port>.\n"); return 1; }
    if (port!=0) { print("srout: output capture is available only for port 0 (COM1/0x3F8).\n"); return 1; }
    print("Following port 0 output (COM1/0x3F8). Press Ctrl+C to stop.\n");
    uint32_t cursor=0, lost=0;
    char line[512]; unsigned line_length=0; int discard_line=0;
    while (!current_task->terminate_requested) {
        uint32_t previous_lost=lost;
        char bytes[256], text[257];
        int32_t count=serial_log_read(bytes,sizeof(bytes),&cursor,&lost);
        if (count<0) { print("srout: serial output unavailable.\n"); break; }
        if (lost!=previous_lost) {
            print("\n[srout] Older output lost (capture overrun).\n");
            line_length=0; discard_line=0;
        }
        unsigned n=0;
        for (int32_t i=0; i<count; i++) if (bytes[i]!='\r') {
            /* Shell output is a string; render embedded NULs visibly. */
            text[n++]=bytes[i] ? bytes[i] : '.';
        }
        text[n]=0;
        if (!*filter) { if (n) print(text); }
        else for (unsigned i=0; i<n; i++) {
            if (text[i]=='\n') {
                line[line_length]=0;
                int matched=0;
                for (unsigned at=0; at<line_length && !matched; at++)
                    matched=has_prefix(line+at,filter);
                if (matched) { print(line); if (discard_line) print(" [truncated]"); print("\n"); }
                line_length=0; discard_line=0;
            } else if (line_length+1<sizeof(line)) line[line_length++]=text[i];
            else discard_line=1;
        }
        if (count<(int32_t)sizeof(bytes)) task_sleep_ms(20);
        else task_yield();
    }
    print("\n");
    return 1;
}

static const char* storage_argument(const char* arg, char* out, unsigned capacity) {
    while (*arg==' ') arg++;
    unsigned n=0;
    while (*arg && *arg!=' ') {
        if (n+1>=capacity) return 0;
        out[n++]=*arg++;
    }
    out[n]=0;
    while (*arg==' ') arg++;
    return arg;
}
static void print_mount_point(const char* device, fs_mount_info_t* mounts, int count) {
    for (int m=0; m<count; m++) if (equal(device,mounts[m].device)) print(mounts[m].target);
}
static int storage_command(const char* command) {
    if (has_prefix(command,"lsblk") && (!command[5] || command[5]==' ')) {
        const char* arg=command+5; while (*arg==' ') arg++;
        if (*arg) { print("Usage: lsblk\n"); return 1; }
        usb_poll();
        fs_mount_info_t mounts[FS_MAX_MOUNTS]; int count=fs_mount_snapshot(mounts);
        print("NAME  TYPE  SIZE(MiB)  MOUNTPOINT\n");
        for (unsigned d=0; d<FS_DISK_COUNT; d++) {
            fs_block_info_t info;
            if (!fs_block_info(d,&info)) continue;
            print(info.name); print("  disk  "); print_u32(info.sectors/2048); print("  ");
            print_mount_point(info.name,mounts,count); print("\n");
            for (unsigned p=0; p<4; p++) if (info.partitions[p].sectors) {
                char name[20]; copy_text(name,info.name,sizeof(name));
                unsigned n=0; while (name[n]) n++;
                name[n++]='p'; name[n++]='1'+p; name[n]=0;
                print("  "); print(name); print("  part  "); print_u32(info.partitions[p].sectors/2048); print("  ");
                print_mount_point(name,mounts,count); print("\n");
            }
        }
    } else if (has_prefix(command,"mount") && (!command[5] || command[5]==' ')) {
        char device[32], target[FS_MAX_PATH];
        const char* rest=storage_argument(command+5,device,sizeof(device));
        if (rest && !device[0]) {
            fs_mount_info_t mounts[FS_MAX_MOUNTS]; int count=fs_mount_snapshot(mounts);
            for (int m=0; m<count; m++) {
                print(mounts[m].device); print(" on "); print(mounts[m].target); print(" type ext4\n");
            }
            if (!count) print("No mounted filesystems.\n");
            return 1;
        }
        rest=rest ? storage_argument(rest,target,sizeof(target)) : 0;
        if (!rest || *rest || !target[0]) print("Usage: mount <device> <absolute-directory>\n");
        else {
            usb_poll();
            const char* error=fs_mount(device,target);
            if (error) { print("mount: "); print(error); print("\n"); }
            else { print("Mounted "); print(device); print(" on "); print(target); print("\n"); }
        }
    } else if ((has_prefix(command,"unmount") && (!command[7] || command[7]==' ')) ||
               (has_prefix(command,"umount") && (!command[6] || command[6]==' '))) {
        char target[FS_MAX_PATH];
        const char* rest=storage_argument(command+(command[1]=='n' ? 7 : 6),target,sizeof(target));
        if (!rest || *rest || !target[0]) print("Usage: unmount <absolute-directory>\n");
        else {
            const char* error=fs_unmount(target);
            if (error) { print("unmount: "); print(error); print("\n"); }
            else { print("Unmounted "); print(target); print("\n"); }
        }
    } else return 0;
    return 1;
}

static void install_usage(void) {
    print("Usage: sudo install <disk> <path-to-os.img>\n"
          "       sudo install <disk> --clone\n"
          "Use lsblk to find the whole target disk.\n");
}

static int install_command(const char* command, int (*read_reply)(char*, uint32_t)) {
    if (!has_prefix(command, "install") || (command[7] && command[7] != ' ')) return 0;
    char device[20], image[FS_MAX_PATH];
    const char* source = storage_argument(command + 7, device, sizeof(device));
    if (!source || !device[0] || !*source) {
        install_usage();
        if (source && !device[0]) storage_command("lsblk");
        return 1;
    }
    if (user_uid() != USER_ROOT) {
        print("install: root required; use sudo.\n");
        return 1;
    }
    int clone = equal(source, "--clone");
    if (!clone && !resolve_path(source, image, 0)) {
        print("install: source image not found.\n");
        return 1;
    }
    usb_poll();
    fs_install_target_t target;
    const char* error = fs_install_probe(device, &target);
    if (!error) {
        print("Target: "); print(target.name); print(" (");
        print_u32(target.sectors / 2048); print(" MiB)\n");
        if (clone)
            print("Source: running boot disk, including its accounts and files.\n");
        else {
            print("Source image: "); print(image); print("\n");
        }
        print("This overwrites the target disk's partition table and data.\nType ERASE ");
        print(target.name); print(" to continue, or Ctrl+C to cancel.\n> ");
        char expected[64], reply[64];
        copy_text(expected, "ERASE ", sizeof(expected));
        copy_text(expected + 6, target.name, sizeof(expected) - 6);
        if (!read_reply || !read_reply(reply, sizeof(reply)) || !equal(expected, reply)) {
            print("Installation cancelled.\n");
            return 1;
        }
        print("Writing and verifying Nixel.\n");
        if (current_task->terminal) print("Ctrl+C cancels the copy.\n");
        error = fs_install_nixel(&target, clone ? 0 : image);
    }
    if (error) {
        print("install: "); print(error); print(".\n");
    } else {
        print("Installation complete. Boot the target\nusing the legacy BIOS boot menu.\n");
    }
    return 1;
}

static int keymap_command(const char* command) {
    if (!has_prefix(command, "keymap") || (command[6] && command[6] != ' ')) return 0;
    const char* argument = command + 6;
    while (*argument == ' ') argument++;
    if (!*argument) {
        char names[FS_MAX_FILES][FS_MAX_FILENAME];
        int total = 0;
        const char* directories[] = {"/usr/share/nixel/keymaps", "/usr/share/nixel"};
        for (unsigned d = 0; d < sizeof(directories) / sizeof(directories[0]); d++) {
            int count = fs_list_dir(directories[d], names);
            for (int i = 0; i < count; i++) {
                int length = 0;
                while (names[i][length]) length++;
                if (length < 6 || names[i][length-5] != '.' || names[i][length-4] != 'k' ||
                    names[i][length-3] != 'm' || names[i][length-2] != 'a' ||
                    names[i][length-1] != 'p') continue;
                print(names[i]); print("\n"); total++;
            }
        }
        if (!total) print("No keyboard layouts installed.\n");
        return 1;
    }
    if (user_uid() != USER_ROOT) { print("keymap: root required; use sudo.\n"); return 1; }
    char name[FS_MAX_FILENAME];
    int length = 0;
    while (argument[length] && argument[length] != ' ' && length < FS_MAX_FILENAME - 1) {
        name[length] = argument[length]; length++;
    }
    name[length] = 0;
    if (!keyboard_load_layout(name)) { print("keymap: layout not found or invalid.\n"); return 1; }
    fs_write_file("/etc/keymap", (const uint8_t*)name, (uint32_t)length);
    print("Keyboard layout: "); print(name); print("\n");
    return 1;
}

static int account_command(const char* command) {
    if (has_prefix(command, "whoami") && !command[6]) {
        const user_t* u = user_by_id(user_uid());
        print(u ? u->name : "unknown"); print("\n");
    } else if (has_prefix(command, "id") && !command[2]) {
        print("uid="); print_u32(user_uid()); print(" gid="); print_u32(user_gid()); print("\n");
    } else if (has_prefix(command, "users") && !command[5]) {
        for (unsigned i = 0; i < USER_COUNT; i++) {
            if (!users[i].name[0]) continue;
            print(users[i].name);
            if (i + 1 < USER_COUNT) print(" ");
        }
        print("\n");
    } else if (has_prefix(command, "useradd ") || has_prefix(command, "passwd ")) {
        int create=has_prefix(command,"useradd ");
        const char* name=command+(create ? 8 : 7);
        if(user_uid()!=USER_ROOT) { print("Root required; use sudo.\n"); return 1; }
        char password[64]={0}, confirm[64]={0};
        print("New password: "); int ok=terminal_read_password(password,sizeof(password));
        if(ok) { print("Confirm password: "); ok=terminal_read_password(confirm,sizeof(confirm)); }
        if(ok && equal(password,confirm)) {
            ok=create ? user_create(name,password) : user_set_password(name,password);
            print(ok ? "Account saved.\n" : "Account update failed.\n");
        } else print("Passwords did not match or input cancelled.\n");
        for(unsigned i=0;i<sizeof(password);i++) {
            ((volatile char*)password)[i]=0; ((volatile char*)confirm)[i]=0;
        }
    } else if (has_prefix(command,"userlock ") || has_prefix(command,"userunlock ")) {
        int locked=has_prefix(command,"userlock ");
        print(user_set_locked(command+(locked ? 9 : 11),locked) ? "Account saved.\n" : "Account update failed (root required; root/service accounts are protected).\n");
    } else if (equal(command, "su")) {
        print("Usage: su <account>\n");
    } else if (has_prefix(command, "su ")) {
        const char* target = command + 3;
        while (*target == ' ') target++;
        if (!*target || !user_switch(target))
            print("Cannot switch user (root required; account must exist).\n");
    } else if (has_prefix(command, "stat ")) {
        fs_stat_t st;
        char path[FS_MAX_PATH];
        if (!resolve_path(command + 5, path, 0) || !fs_stat(path, &st)) print("Cannot stat path.\n");
        else {
            const user_t* u = user_by_id(st.uid);
            print("owner="); print(u ? u->name : "unknown");
            print(" uid="); print_u32(st.uid); print(" gid="); print_u32(st.gid);
            char mode[5] = {'0', '0' + ((st.mode >> 6) & 7), '0' + ((st.mode >> 3) & 7), '0' + (st.mode & 7), 0};
            print(" mode="); print(mode); print("\n");
        }
    } else if (has_prefix(command, "chmod ") || has_prefix(command, "chown ")) {
        int owner = command[2] == 'o';
        const char* arg = command + 6;
        char token[32]; int n = 0;
        while (*arg && *arg != ' ' && n < 31) token[n++] = *arg++;
        token[n] = 0;
        while (*arg == ' ') arg++;
        int ok = 0;
        if (owner) {
            const user_t* u = user_by_name(token);
            char path[FS_MAX_PATH];
            if (u && *arg && resolve_path(arg, path, 0)) ok = fs_chown(path, u->uid);
        } else {
            unsigned mode = 0; int valid = n == 3 || (n == 4 && token[0] == '0');
            for (int i = 0; i < n; i++) {
                if (token[i] < '0' || token[i] > '7') valid = 0;
                mode = (mode << 3) | (token[i] - '0');
            }
            char path[FS_MAX_PATH];
            if (valid && *arg && resolve_path(arg, path, 0)) ok = fs_chmod(path, mode);
        }
        if (!ok) print("Operation failed: check arguments, ownership and permissions.\n");
    } else return 0;
    return 1;
}

void shell_execute_command(const char* command, shell_output_fn output,
                           shell_clear_fn clear, int (*read_reply)(char*, uint32_t)) {
    shell_output = output;
    shell_clear = clear;
    if (!shell_api) return;
    if (shell_api->shell.shell_set_output) shell_api->shell.shell_set_output(output);

    if (command[0] == '>' && command[1] == ' ') command += 2;
    while (*command == ' ') command++;
    char path[FS_MAX_PATH];
    shell_args[0] = '\0';
    if (*command == '\0') return;

    if (has_prefix(command, "sudo") && (!command[4] || command[4] == ' ')) {
        const char* elevated = command + 4;
        while (*elevated == ' ') elevated++;
        if (!*elevated) { print("Usage: sudo <command>\n"); return; }
        int login_shell = equal(elevated, "-i") || equal(elevated, "su");
        uint16_t uid = user_uid(), gid = user_gid();
        if (uid != USER_ROOT) {
            if (!user_can_logon(user_by_id(uid))) {
                print("sudo: this account is not allowed.\n");
                return;
            }
            char password[64] = {0};
            print("[sudo] root password: ");
            int entered = terminal_read_password(password, sizeof(password));
            int authenticated = entered && user_sudo_begin(password);
            for (unsigned i = 0; i < sizeof(password); i++) ((volatile char*)password)[i] = 0;
            if (!authenticated) { print("sudo: authentication failed or cancelled.\n"); return; }
        }
        if (login_shell) {
            current_task->uid = USER_ROOT;
            current_task->gid = USER_ROOT;
            fs_chdir("/root");
            shell_session_t* session = active_session();
            if (session) copy_text(session->cwd, fs_getcwd(), sizeof(session->cwd));
            print("Started root login shell.\n");
        } else {
            shell_execute_command(elevated, output, clear, read_reply);
            current_task->uid = uid;
            current_task->gid = gid;
        }
        return;
    }
    if (keymap_command(command)) return;
    if (account_command(command)) return;
    if (shell_service_command(command, output)) return;
    if (serial_output_command(command)) return;
    if (gpu_diag_command(command)) return;
    if (storage_command(command)) return;
    if (install_command(command, read_reply)) return;
    if ((has_prefix(command, "help") && (!command[4] || command[4] == ' '))) {
        print("Commands:\n"
                    " ver             Show OS version and build ID\n"
                    " pkg <command>   Manage packages (update, list, install, remove)\n"
                    " users / whoami / id   Show accounts or identity\n"
                    " sudo <command>  Run as root (password required)\n"
                    " useradd <name> / passwd <name>  Create account / set password (root)\n"
                    " userlock <name> / userunlock <name>  Disable / enable login (root)\n"
                    " su <account>    Switch identity (root only)\n"
                    " stat <path>     Show ownership and mode\n"
                    " chmod <octal> <path>  Set permissions\n"
                    " chown <account> <path> Set owner (root only)\n"
                    " ps              Show processes and parent PIDs\n"
                    " svc <command>   Manage services (list, status, start, stop, enable)\n"
                    " srout <port> [filter]  Follow serial output (0 = first UART)\n"
                    " gpudiag [run|save]  Intel GPU report (root); run = test engine\n"
                    " ls [path]       List directory or file (exact case)\n"
                    " cd [dir]        Change directory (default home)\n"
                    " mkdir <dir>     Create a directory\n"
                    " lsblk           List disks, partitions and mount points\n"
                    " install         Show Nixel disk installation options\n"
                    " mount [dev dir] List mounts or mount ext4 (root)\n"
                    " unmount <dir>   Unmount a volume (root; also umount)\n"
                    " pwd             Show current directory\n"
                    " rm [-rf] <path>... Remove files (-r: directories)\n"
                    " cat <file>      Read file\n"
                    " echo <t>><file> Write file\n"
                    " view <file>     Open in Viewer\n"
                    " ping <host>     Ping an IPv4 address or DNS hostname\n"
                    " ifconfig        Show network configuration\n"
                    " keymap [name]   List or select an installed keyboard layout\n"
                    " netdev          Show detected network hardware\n"
                    " wifid-status    Show Wi-Fi state and diagnostics\n"
                    " wifi-probe      Probe the SDIO Wi-Fi card\n"
                    " wifi-upload     Upload 88W8686 firmware\n"
                    " clear           Clear screen\n");
    } else if (has_prefix(command, "ver") && (!command[3] || command[3] == ' ')) {
        print(OS_VERSION_DESCRIPTION "\n");
    } else if ((has_prefix(command, "ps") && (!command[2] || command[2] == ' '))) {
        task_info_t processes[MAX_TASKS];
        int count = task_snapshot(processes, MAX_TASKS);
        print("PID  PPID  NAME\n");
        for (int i = 0; i < count; i++) {
            print_u32(processes[i].pid); print("  ");
            print_u32(processes[i].ppid); print("  ");
            print(processes[i].name); print("\n");
        }
    } else if ((has_prefix(command, "clear") && (!command[5] || command[5] == ' '))) {
        if (shell_clear) shell_clear();
    } else if (has_prefix(command, "rm") && (!command[2] || command[2] == ' ')) {
        const char* arg = command + 2;
        int recursive = 0, force = 0, parsing = 1, targets = 0;
        while (*arg) {
            while (*arg == ' ') arg++;
            if (!*arg) break;
            char word[FS_MAX_PATH]; unsigned n = 0;
            while (*arg && *arg != ' ' && n < sizeof(word) - 1) word[n++] = *arg++;
            word[n] = 0;
            if (parsing && word[0] == '-' && word[1]) {
                if (equal(word, "--")) { parsing = 0; continue; }
                for (unsigned i = 1; word[i]; i++) {
                    if (word[i] == 'r' || word[i] == 'R') recursive = 1;
                    else if (word[i] == 'f') force = 1;
                    else { print("rm: unknown option.\n"); return; }
                }
                continue;
            }
            targets++;
            fs_stat_t st;
            if (!resolve_path(word, path, 0) || !fs_stat(path, &st)) {
                if (!force) { print("rm: "); print(word); print(": no such file or directory.\n"); }
            } else if (fs_is_directory(path)) {
                if (!recursive) { print("rm: "); print(word); print(": is a directory (use rm -r).\n"); }
                else if (!rm_tree(path, 0) && !force) { print("rm: "); print(word); print(": cannot remove (permission denied, busy or not empty).\n"); }
            } else if (!fs_delete_file(path) && !force) {
                print("rm: "); print(word); print(": cannot remove (permission denied or disk error).\n");
            }
        }
        if (!targets) print("Usage: rm [-rf] <path>...\n");
    } else if ((has_prefix(command, "ls") && (!command[2] || command[2] == ' ')) ||
               (has_prefix(command, "dir") && (!command[3] || command[3] == ' '))) {
        const char* arg = command + (command[0] == 'l' ? 2 : 3);
        while (*arg == ' ') arg++;
        fs_stat_t st;
        if (!resolve_path(arg, path, 0) || !fs_stat(path, &st) || !fs_access(path, FS_ACCESS_READ))
            print("ls: path not found or permission denied.\n");
        else if (equal(path, "/") || fs_is_directory(path)) {
            char files[FS_MAX_FILES][FS_MAX_FILENAME]; int count = fs_list_dir(path, files);
            if (!count) print("No files found.\n");
            for (int i = 0; i < count; i++) { print(files[i]); print("\n"); }
        } else { print(path); print("\n"); }
    } else if (has_prefix(command, "mkdir") && (!command[5] || command[5] == ' ')) {
        const char* arg = command + 5; while (*arg == ' ') arg++;
        char directory[FS_MAX_PATH]; copy_text(directory, arg, sizeof(directory));
        unsigned length = 0; while (directory[length]) length++;
        while (length && directory[length-1] == ' ') directory[--length] = 0;
        while (length > 1 && directory[length-1] == '/') directory[--length] = 0;
        fs_stat_t st;
        if (!length) print("Usage: mkdir <directory>\n");
        else if (!resolve_path(directory, path, 1))
            print("mkdir: invalid name, missing parent, case mismatch, or permission denied.\n");
        else if (fs_stat(path, &st)) print("mkdir: path already exists.\n");
        else if (fs_mkdir(path) < 0) print("mkdir: cannot create directory (permission denied or disk error).\n");
        else { print("Created "); print(path); print("\n"); }
    } else if (has_prefix(command, "cd") && (!command[2] || command[2] == ' ')) {
        const char* arg = command + 2; while (*arg == ' ') arg++;
        shell_session_t* session = active_session();
        if (!*arg || equal(arg, "~")) arg = user_home();
        if (!session || !resolve_path(arg, path, 0) ||
            (!equal(path, "/") && !fs_is_directory(path)) || !fs_access(path, FS_ACCESS_EXEC))
            print("cd: directory not found (case sensitive) or permission denied.\n");
        else if (fs_chdir(path)) copy_text(session->cwd, fs_getcwd(), sizeof(session->cwd));
    } else if (equal(command, "pwd")) {
        shell_session_t* session = active_session(); print(session ? session->cwd : "/"); print("\n");
    } else if (has_prefix(command, "cat ")) {
        const char* filename = command + 4;
        while (*filename == ' ') filename++;
        if (*filename == '\0') print("Usage: cat <filename>\n");
        else {
            char buffer[512];
            int bytes = resolve_path(filename, path, 0) ? shell_api->fs.read(path, (uint8_t*)buffer, 511) : -1;
            if (bytes < 0) print("Cannot read file (missing or permission denied).\n");
            else { buffer[bytes] = '\0'; print(buffer); print("\n"); }
        }
    } else if (has_prefix(command, "view ")) {
        const char* filename = command + 5;
        while (*filename == ' ') filename++;
        if (*filename == '\0') print("Usage: view <filename.bmp>\n");
        else if (resolve_path(filename, path, 0) && shell_api->shell.shell_open_viewer(path)) {
            print("Loaded "); print(filename); print(" in Viewer\n");
        } else print("Failed to load BMP!\n");
    } else if ((has_prefix(command, "ifconfig") && (!command[8] || command[8] == ' '))) {
        shell_network_ifconfig(shell_output);
    } else if (has_prefix(command, "wifid-status") && (!command[12] || command[12] == ' ')) {
        shell_wifi_status(shell_output);
    } else if (has_prefix(command, "wifi-probe") && (!command[10] || command[10] == ' ')) {
        shell_wifi_probe(shell_output);
    } else if (has_prefix(command, "wifi-upload") && (!command[11] || command[11] == ' ')) {
        shell_wifi_upload(shell_output);
    } else if ((has_prefix(command, "netdev") && (!command[6] || command[6] == ' '))) {
        if (!shell_api || !shell_api->network.get_device_info) {
            print("Network API unavailable.\n");
            print_wifi_device();
            return;
        }

        uint16_t vendor = 0;
        uint16_t device = 0;
        const char* name = 0;
        shell_api->network.get_device_info(&vendor, &device, &name);

        if (vendor == 0 && device == 0) {
            print("No supported PCI network adapter found.\n");
        } else {
            print("PCI Network Device:\n  Name:   ");
            print(name ? name : "Unknown");
            print("\n  Vendor: ");
            print_hex_u16(vendor);
            print("\n  Device: ");
            print_hex_u16(device);
            print("\n");
        }
        print_wifi_device();
    } else if (has_prefix(command, "echo ")) {
        const char* text = command + 5;
        const char* redirect = 0;
        for (const char* scan = text; *scan; scan++) if (*scan == '>') { redirect = scan; break; }
        if (!redirect) { print(text); print("\n"); }
        else {
            char contents[128];
            int length = (int)(redirect - text);
            if (length > 127) length = 127;
            for (int i = 0; i < length; i++) contents[i] = text[i];
            while (length > 0 && contents[length - 1] == ' ') length--;
            contents[length] = '\0';
            const char* filename = redirect + 1;
            while (*filename == ' ') filename++;
            if (*filename == '\0') print("Usage: echo <text> > <file>\n");
            else if (resolve_path(filename, path, 1) && shell_api->fs.write(path, (const uint8_t*)contents, length) >= 0) {
                print("Saved to "); print(filename); print("\n");
            } else print("Write failed!\n");
        }
    } else {
        char name[FS_MAX_PATH];
        int length = 0;
        while (command[length] && command[length] != ' ' && length < FS_MAX_PATH - 1) {
            name[length] = command[length];
            length++;
        }
        name[length] = '\0';
        while (command[length] == ' ') length++;
        int out = 0;
        while (command[length] && out < SHELL_ARGUMENT_MAX - 1)
            shell_args[out++] = command[length++];
        shell_args[out] = '\0';
        int result = resolve_command(name, path) ? app_loader_launch_wait(shell_api, path, shell_args) : -1;
        if (result == 0) return;
        if (result == -2) print("Invalid executable format.\n");
        else print("Unknown cmd. Type 'help'\n");
    }
}

void shell_initialize(os_api_t* api) {
    shell_api = api;
    shell_network_initialize(api);
}

int shell_open_terminal(terminal_t* terminal) {
    MUTEX_GUARD(kernel_mutex);
    for (int i = 0; i < TERMINAL_MAX_INSTANCES; i++) {
        shell_session_t* s = &sessions[i];
        if (s->allocated) continue;
        *s = (shell_session_t){
            .terminal = terminal,
            .uid = current_task ? current_task->uid : USER_REGULAR,
            .gid = current_task ? current_task->gid : USER_REGULAR,
            .allocated = 1,
            .cwd = "/"
        };
        copy_text(s->cwd, user_home(), sizeof(s->cwd));
        if (task_create(shell_service, s, "terminal") < 0) { s->allocated = 0; return -1; }
        return 0;
    }
    return -1;
}
int shell_interrupt(terminal_t* terminal) {
    MUTEX_GUARD(kernel_mutex);
    shell_session_t* s = session_for(terminal);
    if (!s) return 0;
    s->pending = 0;
    if (s->task) {
        if (s->active) s->task->terminate_requested = 1;
        task_terminate_children(s->task->id);
    }
    return s->active;
}
void shell_close_terminal(terminal_t* terminal) {
    MUTEX_GUARD(kernel_mutex);
    shell_session_t* s = session_for(terminal);
    if (!s) return;
    s->closing = 1;
    shell_interrupt(terminal);
}
int shell_submit_command(terminal_t* terminal, const char* command,
                         shell_output_fn output, shell_clear_fn clear) {
    MUTEX_GUARD(kernel_mutex);
    shell_session_t* s = session_for(terminal);
    if (!s || s->closing || s->pending || s->active || !command) return 0;
    uint32_t length = 0;
    while (command[length] && length < SHELL_ARGUMENT_MAX) length++;
    if (length == SHELL_ARGUMENT_MAX) return 0;
    for (uint32_t i = 0; i <= length; i++) s->command[i] = command[i];
    s->output = output; s->clear = clear; s->pending = 1;
    return 1;
}
void shell_service(void* argument) {
    shell_session_t* s = argument;
    mutex_lock(&kernel_mutex);
    s->task = current_task;
    current_task->terminal = s->terminal;
    fs_chdir(s->cwd);
    /* Keep the UID/GID inherited from the authenticated WM session. */
    /* A new shell is independent of the terminal that launched it. */
    current_task->detached = 0;
    mutex_unlock(&kernel_mutex);
    for (;;) {
        mutex_lock(&kernel_mutex);
        if (current_task->terminate_requested) s->closing = 1;
        if (s->closing) {
            terminal_release(s->terminal);
            s->allocated = 0;
            mutex_unlock(&kernel_mutex);
            return;
        }
        if (!s->pending) {
            mutex_unlock(&kernel_mutex);
            task_sleep_ms(1);
            continue;
        }
        char command[SHELL_ARGUMENT_MAX];
        for (unsigned i = 0; i < sizeof(command); i++) command[i] = s->command[i];
        s->pending = 0; s->active = 1;
        current_task->terminate_requested = 0;
        mutex_unlock(&kernel_mutex);
        shell_execute_command(command, s->output, s->clear, terminal_read_reply);
        mutex_lock(&kernel_mutex);
        current_task->terminate_requested = 0;
        s->active = 0;
        if (!s->closing) terminal_command_done(s->terminal);
        mutex_unlock(&kernel_mutex);
    }
}
