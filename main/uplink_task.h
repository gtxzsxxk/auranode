#ifndef UPLINK_TASK_H
#define UPLINK_TASK_H

#include "nvs_config.h"

#include <stdint.h>

typedef enum {
	UPLINK_STATE_OFF,
	UPLINK_STATE_DISCONNECTED,
	UPLINK_STATE_CONNECTING,
	UPLINK_STATE_CONNECTED,
} uplink_state_t;

typedef struct {
	uplink_state_t state;
	uint32_t last_success_ms;
	uint32_t interval_s;
	char mode[16];
} uplink_public_state_t;

void uplink_task_start(const auranode_config_t *cfg);
uplink_public_state_t uplink_get_state(void);

#endif /* UPLINK_TASK_H */
