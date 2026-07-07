#ifndef SYSTEM_COMMANDS_H
#define SYSTEM_COMMANDS_H

#include <stdbool.h>
#include <stdint.h>

void system_commands_init(void);
void system_commands_reboot_delay_ms(uint32_t delay_ms);
void system_commands_factory_reset(void);
bool system_commands_factory_reset_sync(void);
void system_commands_wifi_stop_ap(void);
void system_commands_wifi_stop_sta(void);

#endif /* SYSTEM_COMMANDS_H */
