#ifndef MDNS_MANAGER_H
#define MDNS_MANAGER_H

#include "esp_err.h"

esp_err_t mdns_manager_start(const char *hostname);

#endif /* MDNS_MANAGER_H */
