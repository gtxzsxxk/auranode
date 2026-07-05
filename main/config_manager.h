#ifndef CONFIG_MANAGER_H
#define CONFIG_MANAGER_H

#include "esp_err.h"

#include <stdbool.h>

#define AP_PASSWORD_LEN 13

bool config_manager_is_ap_password_set(void);
esp_err_t config_manager_load_ap_password(void);
esp_err_t config_manager_generate_ap_password(void);
const char *config_manager_get_ap_password(void);

#endif /* CONFIG_MANAGER_H */
