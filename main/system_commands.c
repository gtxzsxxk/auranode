#include "system_commands.h"

#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "wifi_manager.h"

#define TAG		"system_commands"
#define CMD_QUEUE_LEN	4
#define TASK_STACK_SIZE 2048
#define TASK_PRIORITY	2

typedef enum {
	SYS_CMD_REBOOT,
	SYS_CMD_FACTORY_RESET,
	SYS_CMD_WIFI_STOP_AP,
	SYS_CMD_WIFI_STOP_STA,
} system_command_type_t;

typedef struct {
	system_command_type_t type;
	uint32_t delay_ms;
} system_command_t;

static QueueHandle_t s_cmd_queue;

static bool factory_reset(void)
{
	esp_err_t err = nvs_flash_erase_partition("nvs");
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "Failed to erase NVS partition: %s",
			 esp_err_to_name(err));
		return false;
	}
	return true;
}

static void command_task(void *pvParameters)
{
	(void)pvParameters;

	while (1) {
		system_command_t cmd;

		if (xQueueReceive(s_cmd_queue, &cmd, portMAX_DELAY) != pdTRUE)
			continue;

		switch (cmd.type) {
		case SYS_CMD_REBOOT:
			if (cmd.delay_ms > 0)
				vTaskDelay(pdMS_TO_TICKS(cmd.delay_ms));
			ESP_LOGI(TAG, "Rebooting now");
			esp_restart();
			break;
		case SYS_CMD_FACTORY_RESET:
			ESP_LOGI(TAG, "Factory reset requested");
			if (factory_reset()) {
				ESP_LOGI(TAG, "NVS erased; rebooting");
				esp_restart();
			} else {
				ESP_LOGE(TAG,
					 "Factory reset failed; not rebooting");
			}
			break;
		case SYS_CMD_WIFI_STOP_AP:
			wifi_manager_stop_ap();
			break;
		case SYS_CMD_WIFI_STOP_STA:
			wifi_manager_stop_sta();
			break;
		default:
			ESP_LOGW(TAG, "Unknown command %d", (int)cmd.type);
			break;
		}
	}
}

esp_err_t system_commands_init(void)
{
	s_cmd_queue = xQueueCreate(CMD_QUEUE_LEN, sizeof(system_command_t));
	if (s_cmd_queue == NULL) {
		ESP_LOGE(TAG, "Failed to create command queue");
		return ESP_ERR_NO_MEM;
	}

	BaseType_t created =
	    xTaskCreate(command_task, "sys_cmd", TASK_STACK_SIZE, NULL,
			TASK_PRIORITY, NULL);
	if (created != pdPASS) {
		ESP_LOGE(TAG, "Failed to create command task");
		vQueueDelete(s_cmd_queue);
		s_cmd_queue = NULL;
		return ESP_ERR_NO_MEM;
	}

	return ESP_OK;
}

void system_commands_reboot_delay_ms(uint32_t delay_ms)
{
	system_command_t cmd = {
	    .type = SYS_CMD_REBOOT,
	    .delay_ms = delay_ms,
	};

	if (xQueueSend(s_cmd_queue, &cmd, pdMS_TO_TICKS(100)) != pdTRUE)
		ESP_LOGE(TAG, "Failed to queue reboot command");
}

void system_commands_factory_reset(void)
{
	system_command_t cmd = {
	    .type = SYS_CMD_FACTORY_RESET,
	    .delay_ms = 0,
	};

	if (xQueueSend(s_cmd_queue, &cmd, pdMS_TO_TICKS(100)) != pdTRUE)
		ESP_LOGE(TAG, "Failed to queue factory reset command");
}

bool system_commands_wifi_stop_ap(void)
{
	system_command_t cmd = {
	    .type = SYS_CMD_WIFI_STOP_AP,
	    .delay_ms = 0,
	};

	if (xQueueSend(s_cmd_queue, &cmd, pdMS_TO_TICKS(100)) != pdTRUE) {
		ESP_LOGE(TAG, "Failed to queue WiFi stop AP command");
		return false;
	}
	return true;
}

bool system_commands_wifi_stop_sta(void)
{
	system_command_t cmd = {
	    .type = SYS_CMD_WIFI_STOP_STA,
	    .delay_ms = 0,
	};

	if (xQueueSend(s_cmd_queue, &cmd, pdMS_TO_TICKS(100)) != pdTRUE) {
		ESP_LOGE(TAG, "Failed to queue WiFi stop STA command");
		return false;
	}
	return true;
}
