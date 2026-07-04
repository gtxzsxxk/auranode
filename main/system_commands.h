#ifndef SYSTEM_COMMANDS_H
#define SYSTEM_COMMANDS_H

#include <stdint.h>

void system_commands_init(void);
void system_commands_reboot_delay_ms(uint32_t delay_ms);
void system_commands_factory_reset(void);

#endif /* SYSTEM_COMMANDS_H */
