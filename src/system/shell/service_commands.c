#include "service_commands.h"
#include "../services/servicemgr/servicemgr.h"
#include "../../kernel/task.h"
#include "../../kernel/users.h"

#define SVC_INFO_MAX SERVICEMGR_MAX_SERVICES

static shell_output_fn service_output;

static void print(const char* text) {
    if (service_output) service_output(text);
}

static int has_prefix(const char* text, const char* prefix) {
    while (*prefix) {
        if (*text++ != *prefix++) return 0;
    }
    return 1;
}

static int equal(const char* a, const char* b) {
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static void print_u32(uint32_t value) {
    char digits[11];
    int count = 0;
    if (value == 0) { print("0"); return; }
    while (value != 0) {
        digits[count++] = (char)('0' + value % 10);
        value /= 10;
    }
    while (count > 0) {
        char digit[2] = { digits[--count], '\0' };
        print(digit);
    }
}

static void print_u32_field(uint32_t value, unsigned width) {
    unsigned digits = 0;
    uint32_t scan = value;
    do { digits++; scan /= 10; } while (scan);
    print_u32(value);
    while (digits < width) { print(" "); digits++; }
}

static void print_field(const char* text, unsigned width) {
    unsigned length = 0;
    while (text[length]) length++;
    print(text);
    while (length < width) { print(" "); length++; }
}

static void print_unit(const char* name, const char* suffix) {
    char unit[FS_MAX_FILENAME + 8];
    unsigned used = 0;
    while (name[used] && used + 1 < FS_MAX_FILENAME) { unit[used] = name[used]; used++; }
    while (*suffix && used + 1 < sizeof(unit)) unit[used++] = *suffix++;
    unit[used] = 0;
    print_field(unit, 26);
}

static void next_token(const char** cursor, char* out, unsigned capacity) {
    while (**cursor == ' ' || **cursor == '\t') (*cursor)++;
    unsigned used = 0;
    while (**cursor && **cursor != ' ' && **cursor != '\t') {
        if (used + 1 < capacity) out[used++] = **cursor;
        (*cursor)++;
    }
    out[used] = 0;
}

static void list_units(void) {
    servicemgr_info_t units[SVC_INFO_MAX];
    int count = servicemgr_snapshot(units, SVC_INFO_MAX);
    if (count <= 0) {
        print("No service units installed.\n");
        return;
    }
    print_field("UNIT", 26);
    print_field("STATE", 11);
    print_field("ENABLED", 8);
    print_field("PID", 6);
    print("DESCRIPTION\n");
    for (int i = 0; i < count; i++) {
        print_unit(units[i].name, ".service");
        print_field(servicemgr_state_name(units[i].state), 11);
        print_field(units[i].enabled ? "yes" : "no", 8);
        if (units[i].pid) print_u32_field(units[i].pid, 6);
        else print_field("-", 6);
        print(units[i].description[0] ? units[i].description : "-");
        print("\n");
    }
}

static void print_status(const char* name) {
    servicemgr_info_t unit;
    if (!servicemgr_status(name, &unit)) {
        print("svc: unit not found: "); print(name); print("\n");
        return;
    }
    print(unit.name); print(".service - ");
    print(unit.description[0] ? unit.description : "no description");
    print("\n  Loaded:  "); print(unit.enabled ? "enabled" : "disabled");
    print("\n  Active:  "); print(servicemgr_state_name(unit.state));
    if (unit.pid) { print(" (pid "); print_u32(unit.pid); print(")"); }
    print("\n  Restart: ");
    print(unit.restart_always ? "always" : "no");
    if (unit.restart_count) { print(" ("); print_u32(unit.restart_count); print(" restarts)"); }
    print("\n  Exec:    "); print(unit.exec);
    if (unit.args[0]) { print(" "); print(unit.args); }
    print("\n  User:    "); print(unit.user);
    print("\n");
}

static void wait_for(const char* name, int want_running, uint32_t timeout_ms) {
    for (uint32_t waited = 0; waited < timeout_ms; waited += 50) {
        servicemgr_info_t unit;
        if (!servicemgr_status(name, &unit)) return;
        int running = unit.state == SERVICEMGR_RUNNING;
        int done = unit.state == SERVICEMGR_FAILED || unit.state == SERVICEMGR_STOPPED;
        if ((want_running && running) || (!want_running && done)) return;
        if (want_running && done) return;
        task_sleep_ms(50);
    }
}

static int unit_action(const char* verb, const char* name) {
    int result;
    if (equal(verb, "start")) result = servicemgr_start(name);
    else if (equal(verb, "stop")) result = servicemgr_stop(name);
    else if (equal(verb, "restart")) result = servicemgr_restart(name);
    else if (equal(verb, "enable")) result = servicemgr_set_enabled(name, 1);
    else if (equal(verb, "disable")) result = servicemgr_set_enabled(name, 0);
    else return 0;

    if (result == -2) {
        print("svc: unit not found: "); print(name); print("\n");
    } else if (result == -3) {
        print("svc: cannot write "); print(name); print(".service\n");
    } else if (result == -1) {
        print("svc: invalid unit name: "); print(name); print("\n");
    } else if (equal(verb, "start")) {
        wait_for(name, 1, 1000);
        print_status(name);
    } else if (equal(verb, "stop")) {
        wait_for(name, 0, 2000);
        print_status(name);
    } else if (equal(verb, "restart")) {
        wait_for(name, 1, 2000);
        print_status(name);
    } else {
        print(equal(verb, "enable") ? "Enabled " : "Disabled ");
        print(name); print(".service\n");
    }
    return 1;
}

static int is_active(const char* name) {
    servicemgr_info_t unit;
    if (!servicemgr_status(name, &unit)) {
        print("unknown\n");
        return 1;
    }
    print(unit.state == SERVICEMGR_RUNNING ? "active\n" : "inactive\n");
    return 1;
}

static int is_enabled(const char* name) {
    servicemgr_info_t unit;
    if (!servicemgr_status(name, &unit)) {
        print("unknown\n");
        return 1;
    }
    print(unit.enabled ? "enabled\n" : "disabled\n");
    return 1;
}

int shell_service_command(const char* command, shell_output_fn output) {
    const char* cursor;
    if (has_prefix(command, "systemctl") && (!command[9] || command[9] == ' '))
        cursor = command + 9;
    else if (has_prefix(command, "svc") && (!command[3] || command[3] == ' '))
        cursor = command + 3;
    else
        return 0;

    service_output = output;
    while (*cursor == ' ') cursor++;

    char verb[32], name[FS_MAX_FILENAME];
    next_token(&cursor, verb, sizeof(verb));
    next_token(&cursor, name, sizeof(name));

    if (!verb[0] || equal(verb, "list") || equal(verb, "list-units")) {
        list_units();
        return 1;
    }
    if (equal(verb, "help") || equal(verb, "--help")) {
        print("Usage: svc <command> [unit]\n"
              "  list                List service units\n"
              "  status [unit]       Show one unit, or list all units\n"
              "  start <unit>        Start a unit\n"
              "  stop <unit>         Stop a unit\n"
              "  restart <unit>      Restart a unit\n"
              "  enable <unit>       Start the unit at boot\n"
              "  disable <unit>      Do not start the unit at boot\n"
              "  reload              Reload unit files\n"
              "  is-active <unit>    Print active or inactive\n"
              "  is-enabled <unit>   Print enabled or disabled\n"
              "Units are /etc/services/<unit>.service files. systemctl works too.\n");
        return 1;
    }
    if (equal(verb, "reload") || equal(verb, "daemon-reload")) {
        if (user_uid() != USER_ROOT) {
            print("svc: permission denied; use sudo.\n");
            return 1;
        }
        int added = servicemgr_reload();
        if (added < 0) {
            print("svc: service manager is not ready\n");
        } else {
            print("Loaded "); print_u32((uint32_t)added);
            print(" new unit(s).\n");
        }
        return 1;
    }
    if (equal(verb, "status")) {
        if (name[0]) print_status(name);
        else list_units();
        return 1;
    }
    if (equal(verb, "is-active")) {
        if (!name[0]) { print("Usage: svc is-active <unit>\n"); return 1; }
        return is_active(name);
    }
    if (equal(verb, "is-enabled")) {
        if (!name[0]) { print("Usage: svc is-enabled <unit>\n"); return 1; }
        return is_enabled(name);
    }
    if (equal(verb, "start") || equal(verb, "stop") || equal(verb, "restart") ||
        equal(verb, "enable") || equal(verb, "disable")) {
        if (!name[0]) {
            print("Usage: svc "); print(verb); print(" <unit>\n");
            return 1;
        }
        if (user_uid() != USER_ROOT) {
            print("svc: permission denied; use sudo.\n");
            return 1;
        }
        return unit_action(verb, name);
    }

    print("svc: unknown command: "); print(verb);
    print(" (try svc help)\n");
    return 1;
}
