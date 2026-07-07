#ifndef SYSTEM_COMMANDS_H
#define SYSTEM_COMMANDS_H

#include "esp_err.h"

#include <stdbool.h>
#include <stdint.h>

esp_err_t system_commands_init(void);
void system_commands_reboot_delay_ms(uint32_t delay_ms);
void system_commands_factory_reset(void);
bool system_commands_wifi_stop_ap(void);
bool system_commands_wifi_stop_sta(void);

#endif /* SYSTEM_COMMANDS_H */
