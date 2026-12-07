#ifndef SYSTEM_SERVICES_SERVICEMGR_SERVICEMGR_H
#define SYSTEM_SERVICES_SERVICEMGR_SERVICEMGR_H

#include "../../../kernel/os_api.h"
#include "../../../kernel/fs.h"

#define SERVICEMGR_CONFIG_DIR "/etc/services"
#define SERVICEMGR_MAX_SERVICES 16

typedef enum {
    SERVICEMGR_STOPPED = 0,
    SERVICEMGR_STARTING,
    SERVICEMGR_RUNNING,
    SERVICEMGR_STOPPING,
    SERVICEMGR_BACKOFF,
    SERVICEMGR_FAILED
} servicemgr_state_t;

typedef struct {
    char name[FS_MAX_FILENAME];
    char description[64];
    char exec[FS_MAX_PATH];
    char args[64];
    char user[32];
    int enabled;
    int restart_always;
    servicemgr_state_t state;
    uint32_t pid;
    uint32_t restart_count;
} servicemgr_info_t;

void servicemgr_initialize(os_api_t* api);

int servicemgr_start(const char* name);
int servicemgr_stop(const char* name);
int servicemgr_restart(const char* name);
int servicemgr_set_enabled(const char* name, int enabled);
/* Re-scan /etc/services and add units created since boot. */
int servicemgr_reload(void);

int servicemgr_snapshot(servicemgr_info_t* out, int capacity);
int servicemgr_status(const char* name, servicemgr_info_t* out);
const char* servicemgr_state_name(servicemgr_state_t state);

#endif
