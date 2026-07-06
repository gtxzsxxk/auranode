#ifndef TIME_UTILS_H
#define TIME_UTILS_H

#include "esp_timer.h"

#include <stdint.h>

static inline int64_t time_ms(void)
{
	return (int64_t)(esp_timer_get_time() / 1000ULL);
}

#endif /* TIME_UTILS_H */
