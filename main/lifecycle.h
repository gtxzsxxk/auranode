#ifndef LIFECYCLE_H
#define LIFECYCLE_H

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum {
	PHASE_BOOT_CONFIG,
	PHASE_NORMAL_RUN,
} lifecycle_phase_t;

extern lifecycle_phase_t g_phase;
extern SemaphoreHandle_t g_phase_mutex;

esp_err_t lifecycle_init(void);
lifecycle_phase_t lifecycle_get_phase(void);
void lifecycle_set_phase(lifecycle_phase_t phase);
void lifecycle_set_ap_client_count(uint8_t count);

#endif /* LIFECYCLE_H */
