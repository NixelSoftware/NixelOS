#include "../../kernel/mutex.h"
#include "../../kernel/mm.h"
#include "app_loader.h"
#include "../../kernel/fs.h"
#include "../../kernel/task.h"
#include "../../kernel/net/ipv4.h"
#include "../../kernel/drivers/serial.h"
#include "../../kernel/arch/arch.h"
#include "../../kernel/syscall.h"
#include "../graphics/dialog/crash_dialog.h"
#include "../graphics/wm/wm.h"

#define APP_LOAD_LIMIT   0x00300000u
#define APP_BSS_LIMIT    0x00FF0000u
#define APP_ARGUMENT_MAX 256u
#define APP_INSTANCE_MAX 8
#define APP_MAPPED_PAGES ((APP_BSS_LIMIT - APP_VIRTUAL_BASE) / PAGE_SIZE)

typedef struct {
    arch_address_space_t* address_space;
    uint8_t active;
    uint8_t pending_release;
    uint8_t running;
    uint32_t entry, user_stack;
    uint16_t window_references;
    uint32_t context_references;
} app_instance_t;

static app_instance_t app_instances[APP_INSTANCE_MAX];
extern user_crash_info_t last_user_crash;

static int app_instance_find(uint32_t directory_address) {
    for (int i = 0; i < APP_INSTANCE_MAX; i++) {
        if (app_instances[i].active &&
            arch_address_space_root(app_instances[i].address_space) == directory_address)
            return i;
    }
    return -1;
}

uint32_t app_loader_context_enter(uint32_t directory) {
    MUTEX_GUARD(kernel_mutex);
    uint32_t previous = arch_current_address_space();
    int index = app_instance_find(previous);
    /* The previous mapping lives on the caller's stack until leave, including
     * across nested callbacks and sleeps in a different address space. */
    if (index >= 0) app_instances[index].context_references++;
    arch_switch_address_space(directory ? directory : arch_kernel_address_space());
    return previous;
}

void app_loader_context_leave(uint32_t previous) {
    MUTEX_GUARD(kernel_mutex);
    arch_switch_address_space(previous);
    int index = app_instance_find(previous);
    if (index >= 0 && app_instances[index].context_references)
        app_instances[index].context_references--;
}

void app_loader_window_attached(uint32_t directory_address) {
    MUTEX_GUARD(kernel_mutex);
    int index = app_instance_find(directory_address);
    if (index >= 0) app_instances[index].window_references++;
}

void app_loader_window_detached(uint32_t directory_address) {
    MUTEX_GUARD(kernel_mutex);
    int index = app_instance_find(directory_address);
    if (index < 0) return;
    if (app_instances[index].window_references) app_instances[index].window_references--;
    if (!app_instances[index].window_references)
        app_instances[index].pending_release = 1;
}

void app_loader_collect(void) {
    MUTEX_GUARD(kernel_mutex);
    for (int i = 0; i < APP_INSTANCE_MAX; i++) {
        app_instance_t* instance = &app_instances[i];
        if (!instance->active || instance->running || !instance->pending_release ||
            instance->window_references || instance->context_references)
            continue;
        /* kernel_mutex serializes app lifecycle/callback dispatch. Also retain
         * mappings referenced by a suspended task, not just the active CR3. */
        if (task_address_space_in_use(arch_address_space_root(instance->address_space)))
            continue;
        syscall_forget_address_space(arch_address_space_root(instance->address_space));
        ipv4_clear_handlers_for_directory(arch_address_space_root(instance->address_space));
        arch_address_space_destroy(instance->address_space);
        instance->active = 0;
        instance->pending_release = 0;
    }
}

static int app_instance_reserve(void) {
    for (int i = 0; i < APP_INSTANCE_MAX; i++) {
        if (!app_instances[i].active) {
            app_instances[i].active = 1;
            app_instances[i].pending_release = 0;
            app_instances[i].running = 0;
            app_instances[i].window_references = 0;
            app_instances[i].context_references = 0;
            app_instances[i].address_space = 0;
            return i;
        }
    }
    return -1;
}

static int read_candidate(os_api_t* api, const char* path) {
    if (!fs_access(path, FS_ACCESS_READ | FS_ACCESS_EXEC)) return -1;
    int size = api->fs.read(path, 0, 0);
    if (size <= 0 || size > (int)APP_LOAD_LIMIT) return -1;
    return api->fs.read(path, (uint8_t*)APP_VIRTUAL_BASE, APP_LOAD_LIMIT);
}

#ifdef NIXEL_ARM
static int arm_variant(const char* path, char out[FS_MAX_PATH]) {
    unsigned n = 0;
    while (path[n] && n < FS_MAX_PATH - 1u) { out[n] = path[n]; n++; }
    if (n >= 4u && out[n - 4u] == '.' &&
        (out[n - 3u] | 32) == 'b' && (out[n - 2u] | 32) == 'i' &&
        (out[n - 1u] | 32) == 'n')
        n -= 4u;
    if (n + 8u >= FS_MAX_PATH) return 0;
    out[n++] = '_'; out[n++] = 'a'; out[n++] = 'r'; out[n++] = 'm';
    out[n++] = '.'; out[n++] = 'b'; out[n++] = 'i'; out[n++] = 'n';
    out[n] = 0;
    return 1;
}
#endif

static int read_app(os_api_t* api, const char* name, uint8_t* destination) {
    char path[FS_MAX_PATH];
    unsigned length = 0;
    int bare = 1;
    for (unsigned i = 0; name[i]; i++) if (name[i] == '/') bare = 0;
    const char* prefix = bare ? "/usr/bin/" : "";
    while (*prefix) path[length++] = *prefix++;
    for (unsigned i = 0; name[i]; i++) {
        if (length >= FS_MAX_PATH - 5) return -1;
        path[length++] = name[i];
    }
    path[length] = 0;
    (void)destination;
#ifdef NIXEL_ARM
    {
        char arm[FS_MAX_PATH];
        if (arm_variant(path, arm)) {
            int bytes = read_candidate(api, arm);
            if (bytes > 0) return bytes;
        }
    }
#endif
    int bytes = read_candidate(api, path);
    if (bytes > 0) return bytes;
    path[length++] = '.'; path[length++] = 'b'; path[length++] = 'i'; path[length++] = 'n';
    path[length] = 0;
    return read_candidate(api, path);
}

/* Runs on a private kernel stack, independently of the input callback that
 * launched it. A running task pins its mappings even if its last window closes. */
static void app_run(void* argument) {
    app_instance_t* instance = argument;
    arch_switch_address_space(arch_address_space_root(instance->address_space));
    /* Root changes service authorization. */
    arch_enter_user(instance->entry, instance->user_stack);
    wm_user_close_address_space(arch_address_space_root(instance->address_space));
    debug_print("[APP] executable returned\n");
    arch_switch_address_space(arch_kernel_address_space());

    if (last_user_crash.active) {
        last_user_crash.active = 0;
        crash_dialog_show(
            current_task ? current_task->name : "Application",
            last_user_crash.vector,
            last_user_crash.eip,
            last_user_crash.err_code
        );
    }

    mutex_lock(&kernel_mutex);
    instance->running = 0;
    if (!instance->window_references) instance->pending_release = 1;
    app_loader_collect();
    mutex_unlock(&kernel_mutex);
    task_exit();
}

static int app_loader_prepare(os_api_t* api, const char* name, const char* arguments) {
    MUTEX_GUARD(kernel_mutex);
    if (!api || !api->fs.read || !name || !*name) return -1;

    app_loader_collect();
    int slot = app_instance_reserve();
    if (slot < 0) return -3;

    app_instance_t* instance = &app_instances[slot];
    instance->address_space = arch_address_space_create();
    if (!instance->address_space) {
        instance->active = 0;
        return -4;
    }

    for (uint32_t page = 0; page < APP_MAPPED_PAGES; page++) {
        uint32_t virtual_address = APP_VIRTUAL_BASE + page * PAGE_SIZE;
        if (arch_address_space_map(instance->address_space, virtual_address,
                                            1, 0) != 0) {
            arch_address_space_destroy(instance->address_space);
            instance->active = 0;
            return -4;
        }
    }

    char filename[FS_MAX_PATH];
    debug_print("[APP] activating address space\n");
    uint32_t previous_directory = app_loader_context_enter(arch_address_space_root(instance->address_space));
    debug_print("[APP] reading executable\n");
    /* Hold no core/WM lock across disk access. This private mapping belongs
     * to the loader task; reaping is excluded until preparation completes. */
    mutex_unlock(&kernel_mutex);
    int bytes = read_app(api, name, (uint8_t*)filename);
    mutex_lock(&kernel_mutex);
    debug_print("[APP] executable read returned\n");
    if (bytes <= (int)sizeof(app_header_t)) {
        app_loader_context_leave(previous_directory);
        instance->pending_release = 1;
        app_loader_collect();
        return -1;
    }

    app_header_t* header = (app_header_t*)APP_VIRTUAL_BASE;
    int wx_layout = 0;
    app_header_wx_t* wx = (app_header_wx_t*)header;
    if (header->magic == APP_HEADER_MAGIC && header->type == APP_TYPE_USER_WX) {
        uint32_t text_length = wx->text_end > APP_VIRTUAL_BASE ?
            wx->text_end - APP_VIRTUAL_BASE : 0;
        uint32_t data_length = wx->data_end > wx->text_end ?
            wx->data_end - wx->text_end : 0;
        if (bytes <= (int)sizeof(app_header_wx_t) ||
            wx->text_end <= APP_VIRTUAL_BASE + sizeof(app_header_wx_t) ||
            wx->data_end < wx->text_end || wx->bss_end < wx->data_end ||
            (text_length & (PAGE_SIZE - 1u)) ||
            (data_length & (PAGE_SIZE - 1u)) ||
            wx->bss_end > APP_BSS_LIMIT) {
            app_loader_context_leave(previous_directory);
            instance->pending_release = 1;
            app_loader_collect();
            return -2;
        }
        wx_layout = 1;
    } else if (header->magic != APP_HEADER_MAGIC || header->type != APP_TYPE_USER) {
        app_loader_context_leave(previous_directory);
        instance->pending_release = 1;
        app_loader_collect();
        return -2;
    }

    instance->entry = APP_VIRTUAL_BASE +
        (wx_layout ? sizeof(app_header_wx_t) : sizeof(app_header_t));
    {
        uint32_t argument_length = 0;
        const char* source = arguments ? arguments : "";
        while (source[argument_length] && argument_length < APP_ARGUMENT_MAX - 1u)
            argument_length++;
        if (source[argument_length]) {
            app_loader_context_leave(previous_directory);
            instance->pending_release = 1;
            app_loader_collect();
            return -1;
        }

        uint32_t user_arguments = APP_BSS_LIMIT - 512u;
        for (uint32_t i = 0; i < argument_length; i++)
            ((char*)user_arguments)[i] = source[i];
        ((char*)user_arguments)[argument_length] = '\0';

        uint32_t user_stack = APP_BSS_LIMIT - 32u;
        /* Match a cdecl call frame: a return address, then the first argument. */
        *(uint32_t*)user_stack = 0;
        *(uint32_t*)(user_stack + sizeof(uint32_t)) = user_arguments;
        instance->user_stack = user_stack;
#ifdef NIXEL_ARM
        if (wx_layout) {
            uint32_t text_length = wx->text_end - APP_VIRTUAL_BASE;
            uint32_t data_length = wx->data_end - wx->text_end;
            uint32_t bss_length = (wx->bss_end - wx->data_end + PAGE_SIZE - 1u) &
                                   ~(PAGE_SIZE - 1u);
            arch_address_space_protect(instance->address_space, APP_VIRTUAL_BASE,
                                       text_length, 0, 1);
            if (data_length)
                arch_address_space_protect(instance->address_space,
                                           APP_VIRTUAL_BASE + text_length,
                                           data_length, 1, 0);
            if (bss_length)
                arch_address_space_protect(instance->address_space,
                                           APP_VIRTUAL_BASE + text_length + data_length,
                                           bss_length, 1, 0);
        }
#endif
        arch_address_space_protect(instance->address_space,
                                   APP_BSS_LIMIT - PAGE_SIZE, PAGE_SIZE, 1, 0);
    }
    app_loader_context_leave(previous_directory);
    instance->running = 1;
    if (current_task->terminate_requested) {
        instance->running = 0;
        instance->pending_release = 1;
        app_loader_collect();
        return -3;
    }
    return slot;
}

#define APP_LAUNCH_QUEUE 8u
typedef struct {
    os_api_t* api;
    char name[FS_MAX_PATH];
    char arguments[APP_ARGUMENT_MAX];
    uint8_t active;
} launch_request_t;
static launch_request_t launch_requests[APP_LAUNCH_QUEUE];
extern void kernel_user_write(const char*, uint32_t);

static void app_load_worker(void* argument) {
    launch_request_t* request = argument;
    int result = app_loader_prepare(request->api, request->name, request->arguments);
    if (result < 0) {
        static const char message[] = "Cannot launch application (missing, invalid/ring-0 executable, or resources exhausted).\n";
        kernel_user_write(message, sizeof(message)-1u);
    }
    mutex_lock(&kernel_mutex);
    request->active = 0;
    mutex_unlock(&kernel_mutex);
    if (result >= 0) app_run(&app_instances[result]);
}
static int app_loader_queue(os_api_t* api, const char* name, const char* arguments,
                            int detached, uint32_t* generation_out) {
    if (!api || !api->fs.read || !name || !*name) return -1;
    MUTEX_GUARD(kernel_mutex);
    launch_request_t* request = 0;
    for (uint32_t i = 0; i < APP_LAUNCH_QUEUE; i++)
        if (!launch_requests[i].active) { request = &launch_requests[i]; break; }
    if (!request) return -3;
    uint32_t n = 0;
    while (name[n] && n < sizeof(request->name)-1u) { request->name[n] = name[n]; n++; }
    if (name[n]) return -1;
    request->name[n] = 0;
    n = 0;
    const char* source = arguments ? arguments : "";
    while (source[n] && n < sizeof(request->arguments)-1u) { request->arguments[n] = source[n]; n++; }
    if (source[n]) return -1;
    request->arguments[n] = 0;
    request->api = api; request->active = 1;
    int pid = task_create(app_load_worker, request, name);
    if (pid < 0) { request->active = 0; return -3; }
    if (generation_out) *generation_out = task_generation_of(pid);
    if (detached) task_detach_child(pid);
    return pid;
}

int app_loader_launch(os_api_t* api, const char* name, const char* arguments) {
    int pid = app_loader_queue(api, name, arguments, 0, 0);
    return pid < 0 ? pid : 0;
}
int app_loader_launch_wait(os_api_t* api, const char* name, const char* arguments) {
    int pid = app_loader_queue(api, name, arguments, 0, 0);
    if (pid < 0) return pid;
    return task_wait(pid);
}

int app_loader_launch_detached(os_api_t* api, const char* name, const char* arguments) {
    int pid = app_loader_queue(api, name, arguments, 1, 0);
    return pid < 0 ? pid : 0;
}

int app_loader_launch_tracked(os_api_t* api, const char* name,
                              const char* arguments, uint32_t* generation_out) {
    return app_loader_queue(api, name, arguments, 1, generation_out);
}

int app_loader_launch_picker(os_api_t* api, const char* arguments) {
    return app_loader_queue(api, "/usr/bin/files.bin", arguments, 1, 0);
}
