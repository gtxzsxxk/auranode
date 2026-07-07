#include "lifecycle.h"

#include "display.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/task.h"
#include "system_commands.h"
#include "wifi_manager.h"

#define TAG		       "lifecycle"
#define BOOT_CONFIG_TIMEOUT_MS (3 * 60 * 1000)
#define BOOT_CONFIG_TIMEOUT_US (BOOT_CONFIG_TIMEOUT_MS * 1000ULL)

lifecycle_phase_t g_phase;
SemaphoreHandle_t g_phase_mutex;

static uint8_t s_ap_client_count;
static bool s_phase_timer_expired;
static esp_timer_handle_t s_phase_timer;

static void notify_display(void)
{
	extern TaskHandle_t g_display_task_handle;
	if (g_display_task_handle != NULL)
		xTaskNotify(g_display_task_handle, DISPLAY_NOTIFY_PHASE,
			    eSetBits);
}

static void phase_timer_callback(void *arg)
{
	(void)arg;

	xSemaphoreTake(g_phase_mutex, portMAX_DELAY);
	s_phase_timer_expired = true;

	bool sta_connected = wifi_manager_is_sta_connected();
	uint8_t ap_client_count = s_ap_client_count;
	lifecycle_phase_t phase = g_phase;
	xSemaphoreGive(g_phase_mutex);

	if (phase == PHASE_BOOT_CONFIG) {
		if (!sta_connected && ap_client_count == 0) {
			ESP_LOGI(TAG, "3-minute timeout, no clients and no "
				      "STA; stopping AP+STA");
			bool ap_queued = system_commands_wifi_stop_ap();
			bool sta_queued = system_commands_wifi_stop_sta();
			if (!ap_queued || !sta_queued) {
				ESP_LOGE(TAG, "Failed to queue Wi-Fi stop");
				return;
			}
		}

		xSemaphoreTake(g_phase_mutex, portMAX_DELAY);
		g_phase = PHASE_NORMAL_RUN;
		xSemaphoreGive(g_phase_mutex);
		notify_display();
	}
}

esp_err_t lifecycle_init(void)
{
	g_phase_mutex = xSemaphoreCreateMutex();
	if (g_phase_mutex == NULL) {
		ESP_LOGE(TAG, "Failed to create phase mutex");
		return ESP_ERR_NO_MEM;
	}

	g_phase = PHASE_BOOT_CONFIG;
	s_ap_client_count = 0;
	s_phase_timer_expired = false;

	const esp_timer_create_args_t timer_args = {
	    .callback = &phase_timer_callback,
	    .name = "phase_timer",
	};
	ESP_ERROR_CHECK(esp_timer_create(&timer_args, &s_phase_timer));
	ESP_ERROR_CHECK(
	    esp_timer_start_once(s_phase_timer, BOOT_CONFIG_TIMEOUT_US));

	return ESP_OK;
}

lifecycle_phase_t lifecycle_get_phase(void)
{
	xSemaphoreTake(g_phase_mutex, portMAX_DELAY);
	lifecycle_phase_t p = g_phase;
	xSemaphoreGive(g_phase_mutex);
	return p;
}

void lifecycle_set_phase(lifecycle_phase_t phase)
{
	xSemaphoreTake(g_phase_mutex, portMAX_DELAY);
	g_phase = phase;
	xSemaphoreGive(g_phase_mutex);
	notify_display();
}

void lifecycle_set_ap_client_count(uint8_t count)
{
	xSemaphoreTake(g_phase_mutex, portMAX_DELAY);
	s_ap_client_count = count;

	if (s_ap_client_count == 0 && s_phase_timer_expired &&
	    g_phase == PHASE_BOOT_CONFIG) {
		ESP_LOGI(TAG,
			 "Boot-config ended with no AP clients; stopping AP");
		if (system_commands_wifi_stop_ap()) {
			g_phase = PHASE_NORMAL_RUN;
			xSemaphoreGive(g_phase_mutex);
			notify_display();
		} else {
			ESP_LOGE(
			    TAG,
			    "Failed to queue AP stop, staying in boot-config");
			xSemaphoreGive(g_phase_mutex);
		}
		return;
	}

	xSemaphoreGive(g_phase_mutex);
}
