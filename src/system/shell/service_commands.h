#ifndef SYSTEM_SHELL_SERVICE_COMMANDS_H
#define SYSTEM_SHELL_SERVICE_COMMANDS_H

#include "../../kernel/os_api.h"

int shell_service_command(const char* command, shell_output_fn output);

#endif
