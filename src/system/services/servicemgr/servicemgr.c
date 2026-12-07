#include "servicemgr.h"
#include "../../../kernel/drivers/serial.h"
#include "../../../kernel/mutex.h"
#include "../../../kernel/task.h"
#include "../../../kernel/users.h"
#include "../../loader/app_loader.h"

#define SM_FILE_MAX 768
#define SM_POLL_MS 250u
#define SM_BACKOFF_INITIAL 4u
#define SM_BACKOFF_MAX 40u
#define SM_STABLE_TICKS 40u

typedef struct {
    char name[FS_MAX_FILENAME];
    char path[FS_MAX_PATH];
    char description[64];
    char exec[FS_MAX_PATH];
    char args[64];
    char user[32];
    uint8_t enabled;
    uint8_t restart_always;
    uint8_t desired, restart_pending, kill_sent;
    servicemgr_state_t state;
    uint16_t backoff, run_ticks;
    uint32_t pid, generation, restart_count;
} sm_service_t;

static os_api_t* sm_api;
static sm_service_t sm_services[SERVICEMGR_MAX_SERVICES];
static int sm_count, sm_initialized;
static task_event_t sm_wake;

static int sm_equal(const char* a, const char* b) {
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static int sm_has_suffix(const char* text, const char* suffix) {
    unsigned length = 0, tail = 0;
    while (text[length]) length++;
    while (suffix[tail]) tail++;
    if (tail > length) return 0;
    for (unsigned i = 0; i < tail; i++)
        if (text[length - tail + i] != suffix[i]) return 0;
    return 1;
}

static void sm_copy(char* out, const char* in, unsigned capacity) {
    unsigned i = 0;
    while (in[i] && i + 1 < capacity) { out[i] = in[i]; i++; }
    out[i] = 0;
}

static void sm_append(char* out, unsigned capacity, unsigned* used, const char* text) {
    while (*text && *used + 1 < capacity) out[(*used)++] = *text++;
}

static char* sm_trim(char* text) {
    while (*text == ' ' || *text == '\t') text++;
    unsigned length = 0;
    while (text[length]) length++;
    while (length && (text[length - 1] == ' ' || text[length - 1] == '\t' ||
                      text[length - 1] == '\r'))
        text[--length] = 0;
    return text;
}

static int sm_truthy(const char* value) {
    return sm_equal(value, "1") || sm_equal(value, "yes") ||
           sm_equal(value, "on") || sm_equal(value, "true");
}

static int sm_unit_name(const char* input, char out[FS_MAX_FILENAME]) {
    if (!input || !*input) return 0;
    unsigned length = 0;
    while (input[length]) length++;
    if (length >= FS_MAX_FILENAME) return 0;
    sm_copy(out, input, FS_MAX_FILENAME);
    if (sm_has_suffix(out, ".service")) {
        length -= 8;
        out[length] = 0;
    }
    return out[0] != 0;
}

static void sm_unit_path(const char* name, char out[FS_MAX_PATH]) {
    unsigned used = 0;
    sm_append(out, FS_MAX_PATH, &used, SERVICEMGR_CONFIG_DIR "/");
    sm_append(out, FS_MAX_PATH, &used, name);
    sm_append(out, FS_MAX_PATH, &used, ".service");
    if (used < FS_MAX_PATH) out[used] = 0;
}

static void sm_defaults(sm_service_t* service) {
    for (unsigned i = 0; i < sizeof(*service); i++) ((uint8_t*)service)[i] = 0;
    sm_copy(service->user, "root", sizeof(service->user));
}

static int sm_parse_file(const char* path, sm_service_t* service) {
    static uint8_t raw[SM_FILE_MAX];
    int bytes = fs_read_file(path, raw, sizeof(raw) - 1u);
    if (bytes <= 0) return 0;
    raw[bytes] = 0;

    char* cursor = (char*)raw;
    while (*cursor) {
        char* line = cursor;
        char* end = cursor;
        while (*end && *end != '\n') end++;
        char saved = *end;
        *end = 0;

        char* separator = 0;
        for (char* scan = line; *scan; scan++)
            if (*scan == '=') { separator = scan; break; }
        if (separator) {
            *separator = 0;
            char* key = sm_trim(line);
            char* value = sm_trim(separator + 1);
            if (sm_equal(key, "description"))
                sm_copy(service->description, value, sizeof(service->description));
            else if (sm_equal(key, "exec"))
                sm_copy(service->exec, value, sizeof(service->exec));
            else if (sm_equal(key, "args"))
                sm_copy(service->args, value, sizeof(service->args));
            else if (sm_equal(key, "user"))
                sm_copy(service->user, value, sizeof(service->user));
            else if (sm_equal(key, "enabled"))
                service->enabled = sm_truthy(value);
            else if (sm_equal(key, "restart"))
                service->restart_always = sm_equal(value, "always") ||
                    sm_equal(value, "on-failure") || sm_equal(value, "on_failure");
        }

        if (!saved) break;
        cursor = end + 1;
    }
    return service->exec[0] != 0;
}

static void sm_load_all(void) {
    static char names[FS_MAX_FILES][FS_MAX_FILENAME];
    sm_count = 0;
    int count = fs_list_dir(SERVICEMGR_CONFIG_DIR, names);
    for (int i = 0; i < count && sm_count < SERVICEMGR_MAX_SERVICES; i++) {
        if (!sm_has_suffix(names[i], ".service")) continue;
        sm_service_t* service = &sm_services[sm_count];
        sm_defaults(service);
        unsigned length = 0;
        while (names[i][length]) length++;
        length -= 8;
        if (!length || length >= FS_MAX_FILENAME) continue;
        for (unsigned j = 0; j < length; j++) service->name[j] = names[i][j];
        service->name[length] = 0;
        sm_unit_path(service->name, service->path);
        if (!sm_parse_file(service->path, service)) continue;
        sm_count++;
    }
    debug_print("[SVC] loaded ");
    debug_hex((uint32_t)sm_count);
    debug_print(" unit(s)\n");
}

static sm_service_t* sm_find_locked(const char* unit) {
    for (int i = 0; i < sm_count; i++)
        if (sm_equal(sm_services[i].name, unit)) return &sm_services[i];
    return 0;
}

static uint16_t sm_backoff(uint32_t failures) {
    uint16_t ticks = SM_BACKOFF_INITIAL;
    for (uint32_t i = 1; i < failures && ticks < SM_BACKOFF_MAX; i++) ticks *= 2;
    return ticks > SM_BACKOFF_MAX ? SM_BACKOFF_MAX : ticks;
}

static int sm_alive(const sm_service_t* service) {
    if (!service->pid) return 0;
    uint32_t generation = task_generation_of((int)service->pid);
    return generation && generation == service->generation;
}

static void sm_launch_failed(sm_service_t* service) {
    service->pid = 0;
    service->generation = 0;
    service->restart_count++;
    if (service->desired && service->restart_always) {
        service->backoff = sm_backoff(service->restart_count);
        service->state = SERVICEMGR_BACKOFF;
    } else {
        service->desired = 0;
        service->state = SERVICEMGR_FAILED;
    }
    debug_print("[SVC] cannot start ");
    debug_print(service->name);
    debug_print("\n");
}

static void sm_launch(sm_service_t* service) {
    mutex_lock(&kernel_mutex);
    int wanted = service->desired && !service->pid;
    mutex_unlock(&kernel_mutex);
    if (!wanted) return;

    const user_t* user = user_by_name(service->user);
    if (!user) {
        mutex_lock(&kernel_mutex);
        sm_launch_failed(service);
        mutex_unlock(&kernel_mutex);
        return;
    }

    uint16_t old_uid = current_task->uid, old_gid = current_task->gid;
    current_task->uid = user->uid;
    current_task->gid = user->gid;

    uint32_t generation = 0;
    int pid = app_loader_launch_tracked(sm_api, service->exec, service->args, &generation);

    current_task->uid = old_uid;
    current_task->gid = old_gid;

    mutex_lock(&kernel_mutex);
    if (pid > 0) {
        service->pid = (uint32_t)pid;
        service->generation = generation;
        service->kill_sent = 0;
        service->restart_pending = 0;
        service->run_ticks = 0;
        service->state = SERVICEMGR_RUNNING;
        debug_print("[SVC] started ");
        debug_print(service->name);
        debug_print(" pid ");
        debug_hex((uint32_t)pid);
        debug_print("\n");
    } else {
        sm_launch_failed(service);
    }
    mutex_unlock(&kernel_mutex);
}

static void servicemgr_task(void* argument) {
    (void)argument;
    for (;;) {
        int launch = -1;

        mutex_lock(&kernel_mutex);
        for (int i = 0; i < sm_count; i++) {
            sm_service_t* service = &sm_services[i];

            if (service->pid && !sm_alive(service)) {
                service->pid = 0;
                service->generation = 0;
                service->kill_sent = 0;
                debug_print("[SVC] exited ");
                debug_print(service->name);
                debug_print("\n");
                if (!service->desired) {
                    service->state = SERVICEMGR_STOPPED;
                } else if (service->restart_pending) {
                    service->restart_pending = 0;
                    service->backoff = 0;
                    service->state = SERVICEMGR_STARTING;
                } else if (service->restart_always) {
                    service->restart_count++;
                    service->backoff = sm_backoff(service->restart_count);
                    service->state = SERVICEMGR_BACKOFF;
                } else {
                    service->desired = 0;
                    service->state = SERVICEMGR_FAILED;
                }
            }

            if (service->pid && !service->desired && !service->kill_sent) {
                service->kill_sent = 1;
                service->state = SERVICEMGR_STOPPING;
                task_kill_generation(service->pid, service->generation);
            }
            if (service->pid && service->desired && service->restart_pending &&
                !service->kill_sent) {
                service->kill_sent = 1;
                service->state = SERVICEMGR_STOPPING;
                task_kill_generation(service->pid, service->generation);
            }

            if (service->pid && sm_alive(service)) {
                if (service->run_ticks < 0xFFFF) service->run_ticks++;
                if (service->run_ticks > SM_STABLE_TICKS) service->restart_count = 0;
            }

            if (!service->pid && service->desired) {
                if (service->backoff) service->backoff--;
                if (!service->backoff && launch < 0) {
                    service->state = SERVICEMGR_STARTING;
                    launch = i;
                }
            }
        }
        mutex_unlock(&kernel_mutex);

        if (launch >= 0) sm_launch(&sm_services[launch]);
        task_event_wait_ms(&sm_wake, SM_POLL_MS);
    }
}

void servicemgr_initialize(os_api_t* api) {
    if (sm_initialized) return;
    if (!api) return;
    sm_api = api;
    sm_load_all();
    for (int i = 0; i < sm_count; i++) {
        sm_services[i].desired = sm_services[i].enabled;
        sm_services[i].state = sm_services[i].enabled ?
            SERVICEMGR_STARTING : SERVICEMGR_STOPPED;
    }
    sm_initialized = 1;
    if (sm_count) fs_chdir("/");
    if (sm_count && task_create_nice(servicemgr_task, 0, "servicemgr", 4) < 0) {
        debug_print("[SVC] cannot create supervisor task\n");
    }
}

int servicemgr_start(const char* name) {
    if (!sm_initialized) return -2;
    char unit[FS_MAX_FILENAME];
    if (!sm_unit_name(name, unit)) return -1;
    mutex_lock(&kernel_mutex);
    sm_service_t* service = sm_find_locked(unit);
    if (!service) { mutex_unlock(&kernel_mutex); return -2; }
    service->desired = 1;
    service->backoff = 0;
    service->restart_count = 0;
    if (service->pid) {
        if (service->kill_sent) service->restart_pending = 1;
    } else {
        service->restart_pending = 0;
        service->state = SERVICEMGR_STARTING;
    }
    mutex_unlock(&kernel_mutex);
    task_event_signal(&sm_wake);
    return 0;
}

int servicemgr_stop(const char* name) {
    if (!sm_initialized) return -2;
    char unit[FS_MAX_FILENAME];
    if (!sm_unit_name(name, unit)) return -1;
    mutex_lock(&kernel_mutex);
    sm_service_t* service = sm_find_locked(unit);
    if (!service) { mutex_unlock(&kernel_mutex); return -2; }
    service->desired = 0;
    service->restart_pending = 0;
    service->backoff = 0;
    service->state = service->pid ? SERVICEMGR_STOPPING : SERVICEMGR_STOPPED;
    mutex_unlock(&kernel_mutex);
    task_event_signal(&sm_wake);
    return 0;
}

int servicemgr_restart(const char* name) {
    if (!sm_initialized) return -2;
    char unit[FS_MAX_FILENAME];
    if (!sm_unit_name(name, unit)) return -1;
    mutex_lock(&kernel_mutex);
    sm_service_t* service = sm_find_locked(unit);
    if (!service) { mutex_unlock(&kernel_mutex); return -2; }
    service->desired = 1;
    service->restart_pending = 1;
    service->kill_sent = 0;
    service->backoff = 0;
    service->restart_count = 0;
    service->state = SERVICEMGR_STARTING;
    mutex_unlock(&kernel_mutex);
    task_event_signal(&sm_wake);
    return 0;
}

static int sm_write_config(const sm_service_t* service) {
    char data[SM_FILE_MAX];
    unsigned used = 0;
    sm_append(data, sizeof(data), &used, "description=");
    sm_append(data, sizeof(data), &used, service->description);
    sm_append(data, sizeof(data), &used, "\nexec=");
    sm_append(data, sizeof(data), &used, service->exec);
    sm_append(data, sizeof(data), &used, "\nargs=");
    sm_append(data, sizeof(data), &used, service->args);
    sm_append(data, sizeof(data), &used, "\nuser=");
    sm_append(data, sizeof(data), &used, service->user);
    sm_append(data, sizeof(data), &used, "\nrestart=");
    sm_append(data, sizeof(data), &used, service->restart_always ? "always" : "no");
    sm_append(data, sizeof(data), &used, "\nenabled=");
    sm_append(data, sizeof(data), &used, service->enabled ? "1" : "0");
    sm_append(data, sizeof(data), &used, "\n");
    if (used < sizeof(data)) data[used] = 0;
    return fs_write_file(service->path, (const uint8_t*)data, used) >= 0 ? 0 : -1;
}

int servicemgr_reload(void) {
    static char names[FS_MAX_FILES][FS_MAX_FILENAME];
    static sm_service_t pending[SERVICEMGR_MAX_SERVICES];
    int pending_count = 0;
    int added = 0;

    if (!sm_initialized) return -2;
    int count = fs_list_dir(SERVICEMGR_CONFIG_DIR, names);
    for (int i = 0; i < count && pending_count < SERVICEMGR_MAX_SERVICES; i++) {
        if (!sm_has_suffix(names[i], ".service")) continue;
        sm_service_t* service = &pending[pending_count];
        sm_defaults(service);
        unsigned length = 0;
        while (names[i][length]) length++;
        length -= 8;
        if (!length || length >= FS_MAX_FILENAME) continue;
        for (unsigned j = 0; j < length; j++) service->name[j] = names[i][j];
        service->name[length] = 0;
        sm_unit_path(service->name, service->path);
        if (!sm_parse_file(service->path, service)) continue;
        pending_count++;
    }

    mutex_lock(&kernel_mutex);
    for (int i = 0; i < pending_count; i++) {
        if (sm_find_locked(pending[i].name)) continue;
        if (sm_count >= SERVICEMGR_MAX_SERVICES) break;
        sm_services[sm_count] = pending[i];
        sm_services[sm_count].desired = pending[i].enabled;
        sm_services[sm_count].state = pending[i].enabled ?
            SERVICEMGR_STARTING : SERVICEMGR_STOPPED;
        sm_count++;
        added++;
    }
    mutex_unlock(&kernel_mutex);
    if (added) task_event_signal(&sm_wake);
    return added;
}

int servicemgr_set_enabled(const char* name, int enabled) {    if (!sm_initialized) return -2;
    char unit[FS_MAX_FILENAME];
    if (!sm_unit_name(name, unit)) return -1;
    mutex_lock(&kernel_mutex);
    sm_service_t* service = sm_find_locked(unit);
    if (!service) { mutex_unlock(&kernel_mutex); return -2; }
    service->enabled = enabled ? 1 : 0;
    sm_service_t saved = *service;
    mutex_unlock(&kernel_mutex);

    if (sm_write_config(&saved) < 0) {
        mutex_lock(&kernel_mutex);
        service->enabled = enabled ? 0 : 1;
        mutex_unlock(&kernel_mutex);
        return -3;
    }
    return 0;
}

static void sm_export(const sm_service_t* source, servicemgr_info_t* out) {
    sm_copy(out->name, source->name, sizeof(out->name));
    sm_copy(out->description, source->description, sizeof(out->description));
    sm_copy(out->exec, source->exec, sizeof(out->exec));
    sm_copy(out->args, source->args, sizeof(out->args));
    sm_copy(out->user, source->user, sizeof(out->user));
    out->enabled = source->enabled;
    out->restart_always = source->restart_always;
    out->state = source->state;
    out->pid = source->pid;
    out->restart_count = source->restart_count;
}

int servicemgr_snapshot(servicemgr_info_t* out, int capacity) {
    if (!out || capacity < 0) return -1;
    mutex_lock(&kernel_mutex);
    int count = sm_count < capacity ? sm_count : capacity;
    for (int i = 0; i < count; i++) sm_export(&sm_services[i], &out[i]);
    mutex_unlock(&kernel_mutex);
    return count;
}

int servicemgr_status(const char* name, servicemgr_info_t* out) {
    if (!out || !sm_initialized) return 0;
    char unit[FS_MAX_FILENAME];
    if (!sm_unit_name(name, unit)) return 0;
    mutex_lock(&kernel_mutex);
    sm_service_t* service = sm_find_locked(unit);
    if (!service) { mutex_unlock(&kernel_mutex); return 0; }
    sm_export(service, out);
    mutex_unlock(&kernel_mutex);
    return 1;
}

const char* servicemgr_state_name(servicemgr_state_t state) {
    switch (state) {
    case SERVICEMGR_STARTING: return "starting";
    case SERVICEMGR_RUNNING:  return "running";
    case SERVICEMGR_STOPPING: return "stopping";
    case SERVICEMGR_BACKOFF:  return "backoff";
    case SERVICEMGR_FAILED:   return "failed";
    default:                  return "stopped";
    }
}
