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

typedef enum {
	UPLINK_ERR_NONE,
	UPLINK_ERR_CLIENT,    /* 4xx, bad URL, redirect — likely config error */
	UPLINK_ERR_SERVER,    /* 5xx */
	UPLINK_ERR_TRANSPORT, /* TCP connect/read/write/reset errors */
	UPLINK_ERR_TIMEOUT,   /* connection/read/handshake timeout */
	UPLINK_ERR_DNS,	      /* hostname resolution failure */
	UPLINK_ERR_TLS_CERT, /* certificate / CN / hostname verification failure
			      */
	UPLINK_ERR_TLS,	     /* other TLS/handshake failures */
	UPLINK_ERR_UNKNOWN,
} uplink_error_category_t;

#define UPLINK_ERROR_TEXT_LEN 20

typedef struct {
	uplink_state_t state;
	uint32_t last_success_ms;
	uint32_t interval_s;
	char mode[16];
	int last_status_code;
	uplink_error_category_t last_error_category;
	char last_error_text[UPLINK_ERROR_TEXT_LEN];
} uplink_public_state_t;

void uplink_task_start(const auranode_config_t *cfg);
uplink_public_state_t uplink_get_state(void);

#endif /* UPLINK_TASK_H */
