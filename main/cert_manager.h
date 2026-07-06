#ifndef CERT_MANAGER_H
#define CERT_MANAGER_H

#include "esp_err.h"

esp_err_t cert_manager_init(void);

const char *cert_manager_get_cert_pem(void);
const char *cert_manager_get_key_pem(void);

#endif /* CERT_MANAGER_H */
