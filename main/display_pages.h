#ifndef DISPLAY_PAGES_H
#define DISPLAY_PAGES_H

#include "display.h"
#include "lifecycle.h"
#include "wifi_manager.h"

#include <stdint.h>

typedef enum {
	PAGE_HOME = 0,
	PAGE_NETWORK,
	PAGE_SETUP,
	PAGE_DATA_LINK,
	PAGE_COUNT,
} display_page_t;

void display_pages_render(display_page_t page, lifecycle_phase_t phase,
			  const sensor_data_t *sensor,
			  const network_state_t *net);

display_page_t display_pages_next(lifecycle_phase_t phase,
				  display_page_t current);
uint32_t display_pages_dwell_ms(lifecycle_phase_t phase,
				display_page_t current);

#endif /* DISPLAY_PAGES_H */
