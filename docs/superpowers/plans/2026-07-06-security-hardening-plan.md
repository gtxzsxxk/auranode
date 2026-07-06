# AuraNode Security Hardening Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Apply P0 security fixes to AuraNode firmware so it can be shipped as a product: HTTPS-only web admin, per-device AP password, encrypted MQTT/HTTP uplink, encrypted NVS, and stability fixes.

**Architecture:** Move web server to `esp_https_server` with a build-time generated self-signed certificate stored in NVS. Replace the legacy `thingsboard` uplink mode with `mqtt` and `http` modes that default to TLS/HTTPS using an embedded CA bundle. Generate the AP password at first boot and use it for WiFi AP auth and web admin auth. Enable NVS encryption and provide a release script for Flash Encryption + Secure Boot.

**Tech Stack:** ESP-IDF v6.0.2, ESP32-C3, mbedTLS, `esp_https_server`, `esp_http_client`, `esp_mqtt`, u8g2, FreeRTOS, Python 3.

## Global Constraints

- Target chip: ESP32-C3 (RISC-V single-core, limited RAM).
- Build system: ESP-IDF v6.0.2 with `MINIMAL_BUILD ON`.
- C/H files formatted with `clang-format` (Linux Kernel style).
- New components must be added to `main/CMakeLists.txt` via `PRIV_REQUIRES`/`REQUIRES`.
- No interactive prompts; all user communication is plain text.
- HTTP 80 is **not** used; only HTTPS 443.
- `thingsboard` uplink mode is removed; use generic `mqtt` or `http`.
- AP password = web admin password.
- All TLS clients use a single embedded CA bundle.

---

## File Map

| File | Responsibility |
|------|---------------|
| `main/web_server.c` / `.h` | HTTPS server, auth, rate limiting, API handlers |
| `main/config_manager.c` / `.h` | AP password generation/retrieval, session management helpers (new) |
| `main/cert_manager.c` / `.h` | Load device cert/key from NVS (new) |
| `main/uplink_task.c` / `.h` | Refactor uplink: `none`/`mqtt`/`http`, TLS/HTTPS defaults |
| `main/nvs_config.c` / `.h` | Remove `tb_host`/`tb_token`, add `ap_password`, NVS encryption |
| `main/wifi_manager.c` | Use generated AP password, remove open-network fallback, fix reboot loop/deadlock |
| `main/lifecycle.c` | Fix timer callback deadlock |
| `main/display_pages.c` | Update setup page URL lines |
| `main/string_utils.c` | `memcpy` -> `memmove`, fix `parse_form_field` edge case |
| `main/web/index.html` | Login page, updated uplink forms, HTTPS URL display |
| `tools/generate_device_cert.py` | Generate RSA self-signed cert + key (new) |
| `tools/build_nvs_with_cert.py` | Generate NVS partition image with cert/key (new) |
| `tools/build_ca_bundle.py` | Concatenate `./certs/*.pem` into `ca_bundle.pem` (new) |
| `tools/release_build.sh` | Enable Secure Boot + Flash Encryption and build (new) |
| `main/CMakeLists.txt` | Integrate cert/NVS/CA bundle generation |
| `sdkconfig` | Enable NVS encryption, stack checks |

---

### Task 1: Certificate and CA Bundle Tooling

**Files:**
- Create: `tools/generate_device_cert.py`
- Create: `tools/build_nvs_with_cert.py`
- Create: `tools/build_ca_bundle.py`
- Create: `./certs/isrg_root_x1.pem`
- Modify: `main/CMakeLists.txt`

**Interfaces:**
- Produces: `build/device_cert.pem`, `build/device_key.pem`, `build/nvs_config.bin`, `build/ca_bundle.pem`
- Produces CMake targets: `device_cert`, `nvs_config_bin`, `ca_bundle`

- [ ] **Step 1: Add ISRG Root X1 certificate**

Download the PEM for Let's Encrypt ISRG Root X1 and save to `./certs/isrg_root_x1.pem`.

- [ ] **Step 2: Implement `tools/build_ca_bundle.py`**

```python
#!/usr/bin/env python3
import argparse
import glob
import os


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--certs-dir", default="./certs")
    parser.add_argument("--output", default="build/ca_bundle.pem")
    args = parser.parse_args()

    os.makedirs(os.path.dirname(args.output), exist_ok=True)
    with open(args.output, "w") as out:
        for path in sorted(glob.glob(os.path.join(args.certs_dir, "*.pem"))):
            with open(path) as f:
                out.write(f.read())
            if not out.write("\n"):
                pass


if __name__ == "__main__":
    main()
```

- [ ] **Step 3: Implement `tools/generate_device_cert.py`**

```python
#!/usr/bin/env python3
import argparse
import datetime
import os
from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import rsa


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--hostname", default="auranode-default.local")
    parser.add_argument("--validity", type=int, default=3650)
    parser.add_argument("--out-cert", default="build/device_cert.pem")
    parser.add_argument("--out-key", default="build/device_key.pem")
    args = parser.parse_args()

    os.makedirs(os.path.dirname(args.out_cert), exist_ok=True)

    key = rsa.generate_private_key(public_exponent=65537, key_size=2048)
    subject = issuer = x509.Name([
        x509.NameAttribute(x509.NameOID.COMMON_NAME, args.hostname),
    ])
    cert = (
        x509.CertificateBuilder()
        .subject_name(subject)
        .issuer_name(issuer)
        .public_key(key.public_key())
        .serial_number(x509.random_serial_number())
        .not_valid_before(datetime.datetime.utcnow())
        .not_valid_after(datetime.datetime.utcnow() + datetime.timedelta(days=args.validity))
        .add_extension(x509.SubjectAlternativeName([x509.DNSName(args.hostname)]), critical=False)
        .sign(key, hashes.SHA256())
    )

    with open(args.out_cert, "wb") as f:
        f.write(cert.public_bytes(serialization.Encoding.PEM))
    with open(args.out_key, "wb") as f:
        f.write(key.private_bytes(
            encoding=serialization.Encoding.PEM,
            format=serialization.PrivateFormat.TraditionalOpenSSL,
            encryption_algorithm=serialization.NoEncryption(),
        ))


if __name__ == "__main__":
    main()
```

Requires `pip install cryptography`.

- [ ] **Step 4: Implement `tools/build_nvs_with_cert.py`**

```python
#!/usr/bin/env python3
import argparse
import csv
import os
import subprocess
import sys


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cert", required=True)
    parser.add_argument("--key", required=True)
    parser.add_argument("--csv", default="main/config/nvs_config.csv")
    parser.add_argument("--output", default="build/nvs_config.bin")
    parser.add_argument("--size", default="0x6000")
    args = parser.parse_args()

    os.makedirs(os.path.dirname(args.output), exist_ok=True)

    # Copy base CSV and append cert/key as file entries
    with open(args.csv) as f:
        rows = list(csv.reader(f))

    rows = [r for r in rows if r[0] not in ("device_cert", "device_key")]
    rows.append(["device_cert", "file", "string", args.cert])
    rows.append(["device_key", "file", "string", args.key])

    tmp_csv = "build/nvs_config_with_cert.csv"
    with open(tmp_csv, "w", newline="") as f:
        csv.writer(f).writerows(rows)

    idf_path = os.environ["IDF_PATH"]
    generator = os.path.join(
        idf_path,
        "components/nvs_flash/nvs_partition_generator/nvs_partition_gen.py",
    )
    subprocess.check_call([
        sys.executable, generator,
        "--input", tmp_csv,
        "--output", args.output,
        "--size", args.size,
    ])


if __name__ == "__main__":
    main()
```

- [ ] **Step 5: Wire tooling into `main/CMakeLists.txt`**

Add before `idf_component_register`:

```cmake
# CA bundle
set(CA_BUNDLE "${CMAKE_BINARY_DIR}/ca_bundle.pem")
add_custom_command(
    OUTPUT ${CA_BUNDLE}
    COMMAND ${CMAKE_COMMAND} -E env python3 ${CMAKE_CURRENT_SOURCE_DIR}/../../tools/build_ca_bundle.py --output ${CA_BUNDLE}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../../certs/isrg_root_x1.pem
    COMMENT "Building CA bundle"
)
add_custom_target(ca_bundle DEPENDS ${CA_BUNDLE})

# Device certificate
set(DEVICE_CERT "${CMAKE_BINARY_DIR}/device_cert.pem")
set(DEVICE_KEY "${CMAKE_BINARY_DIR}/device_key.pem")
add_custom_command(
    OUTPUT ${DEVICE_CERT} ${DEVICE_KEY}
    COMMAND ${CMAKE_COMMAND} -E env python3 ${CMAKE_CURRENT_SOURCE_DIR}/../../tools/generate_device_cert.py
        --hostname auranode-default.local
        --out-cert ${DEVICE_CERT}
        --out-key ${DEVICE_KEY}
    COMMENT "Generating device certificate"
)
add_custom_target(device_cert DEPENDS ${DEVICE_CERT} ${DEVICE_KEY})

# NVS partition image with cert/key
set(NVS_CONFIG_BIN "${CMAKE_BINARY_DIR}/nvs_config.bin")
add_custom_command(
    OUTPUT ${NVS_CONFIG_BIN}
    COMMAND ${CMAKE_COMMAND} -E env python3 ${CMAKE_CURRENT_SOURCE_DIR}/../../tools/build_nvs_with_cert.py
        --cert ${DEVICE_CERT} --key ${DEVICE_KEY}
        --csv ${CMAKE_CURRENT_SOURCE_DIR}/config/nvs_config.csv
        --output ${NVS_CONFIG_BIN}
    DEPENDS ${DEVICE_CERT} ${DEVICE_KEY}
    COMMENT "Building NVS partition with device certificate"
)
add_custom_target(nvs_config_bin DEPENDS ${NVS_CONFIG_BIN})

# Embed CA bundle
target_add_binary_data(${COMPONENT_LIB} ${CA_BUNDLE} BINARY)
```

Also add `add_dependencies(${COMPONENT_LIB} ca_bundle device_cert nvs_config_bin)`.

- [ ] **Step 6: Create base NVS CSV `main/config/nvs_config.csv`**

```csv
key,type,encoding,value
storage,namespace,,
uplink_mode,data,string,none
wifi_ssid,data,string,
wifi_pass,data,string,
mqtt_host,data,string,
mqtt_port,data,u16,1883
mqtt_user,data,string,
mqtt_pass,data,string,
mqtt_topic,data,string,
uplink_interval_s,data,u16,30
uplink_device_name,data,string,
ap_password,data,string,
device_cert,file,string,build/device_cert.pem
device_key,file,string,build/device_key.pem
```

- [ ] **Step 7: Verify build artifacts**

Run:
```bash
source ~/.espressif/tools/activate_idf_v6.0.2.sh
idf.py set-target esp32c3
idf.py build
```

Expected: `build/ca_bundle.pem`, `build/device_cert.pem`, `build/device_key.pem`, `build/nvs_config.bin` exist and `strings build/auranode.bin | grep -i 'BEGIN CERTIFICATE'` shows embedded cert.

- [ ] **Step 8: Commit**

```bash
git add tools/ certs/ main/config/nvs_config.csv main/CMakeLists.txt
git commit -m "feat(tools): add cert generation, CA bundle, and NVS partition tooling"
```

---

### Task 2: Certificate Manager

**Files:**
- Create: `main/cert_manager.c`
- Create: `main/cert_manager.h`
- Modify: `main/CMakeLists.txt`

**Interfaces:**
- Produces: `cert_manager_get_cert_pem()`, `cert_manager_get_key_pem()`

- [ ] **Step 1: Define header `main/cert_manager.h`**

```c
#ifndef CERT_MANAGER_H
#define CERT_MANAGER_H

#include "esp_err.h"

esp_err_t cert_manager_init(void);

const char *cert_manager_get_cert_pem(void);
const char *cert_manager_get_key_pem(void);

#endif /* CERT_MANAGER_H */
```

- [ ] **Step 2: Implement `main/cert_manager.c`**

```c
#include "cert_manager.h"

#include "nvs.h"
#include "nvs_flash.h"
#include "string.h"

#define TAG "cert_manager"
#define NVS_NAMESPACE "storage"

static char s_cert_pem[2048];
static char s_key_pem[2048];

esp_err_t cert_manager_init(void)
{
	nvs_handle_t handle;
	esp_err_t err;
	size_t len;

	err = nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle);
	if (err != ESP_OK)
		return err;

	len = sizeof(s_cert_pem);
	err = nvs_get_str(handle, "device_cert", s_cert_pem, &len);
	if (err != ESP_OK) {
		nvs_close(handle);
		return err;
	}

	len = sizeof(s_key_pem);
	err = nvs_get_str(handle, "device_key", s_key_pem, &len);

	nvs_close(handle);
	return err;
}

const char *cert_manager_get_cert_pem(void)
{
	return s_cert_pem;
}

const char *cert_manager_get_key_pem(void)
{
	return s_key_pem;
}
```

- [ ] **Step 3: Register in `main/CMakeLists.txt`**

Add `cert_manager.c` to `SRCS`.

- [ ] **Step 4: Test by calling from a temporary log in `app_main`**

```c
ESP_ERROR_CHECK(cert_manager_init());
ESP_LOGI("test", "cert len=%zu", strlen(cert_manager_get_cert_pem()));
```

Flash and verify cert loads. Remove temporary log after test.

- [ ] **Step 5: Commit**

```bash
git add main/cert_manager.c main/cert_manager.h main/CMakeLists.txt
git commit -m "feat(cert): load device HTTPS cert/key from NVS"
```

---

### Task 3: AP Password Generation and Storage

**Files:**
- Create: `main/config_manager.c`
- Create: `main/config_manager.h`
- Modify: `main/nvs_config.c`
- Modify: `main/nvs_config.h`
- Modify: `main/wifi_manager.c`
- Modify: `main/CMakeLists.txt`

**Interfaces:**
- Produces: `config_manager_get_ap_password()`, `config_manager_generate_ap_password()`, `config_manager_is_ap_password_set()`
- Consumes: `nvs_config_load()` structure

- [ ] **Step 1: Update `main/nvs_config.h`**

Add `char ap_password[AP_PASSWORD_LEN];` to `auranode_config_t`.

```c
#define AP_PASSWORD_LEN 13

#define WIFI_SSID_LEN 33
#define HOST_LEN 65
#define TOKEN_LEN 32
#define USER_LEN 65
#define PASS_LEN 65
#define TOPIC_LEN 65

typedef struct {
	char uplink_device_name[33];
	char wifi_ssid[WIFI_SSID_LEN];
	char wifi_pass[PASS_LEN];
	char uplink_mode[16];
	char mqtt_host[HOST_LEN];
	uint16_t mqtt_port;
	char mqtt_user[USER_LEN];
	char mqtt_pass[PASS_LEN];
	char mqtt_topic[TOPIC_LEN];
	uint16_t uplink_interval_s;
	char ap_password[AP_PASSWORD_LEN];
} auranode_config_t;
```

Remove `tb_host` and `tb_token` fields.

- [ ] **Step 2: Update `main/nvs_config.c`**

Remove `load_str`/`nvs_set_str` calls for `tb_host`/`tb_token`. Add for `ap_password`.

In `nvs_config_load_default`, leave `ap_password` empty so first-boot generation can detect it.

- [ ] **Step 3: Create `main/config_manager.h`**

```c
#ifndef CONFIG_MANAGER_H
#define CONFIG_MANAGER_H

#include "esp_err.h"
#include <stdbool.h>

#define AP_PASSWORD_LEN 13

bool config_manager_is_ap_password_set(void);
esp_err_t config_manager_generate_ap_password(void);
const char *config_manager_get_ap_password(void);

#endif /* CONFIG_MANAGER_H */
```

- [ ] **Step 4: Implement `main/config_manager.c`**

```c
#include "config_manager.h"

#include "esp_log.h"
#include "esp_random.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "nvs_config.h"
#include "string.h"

#define TAG "config_manager"
#define NVS_NAMESPACE "storage"

static const char s_charset[] = "abcdefghjkmnpqrstuvwxyz23456789";
static char s_ap_password[AP_PASSWORD_LEN];

bool config_manager_is_ap_password_set(void)
{
	return s_ap_password[0] != '\0';
}

static void random_password(char *out, size_t len)
{
	for (size_t i = 0; i < len - 1; i++) {
		uint32_t r = esp_random();
		out[i] = s_charset[r % (sizeof(s_charset) - 1)];
	}
	out[len - 1] = '\0';
}

esp_err_t config_manager_generate_ap_password(void)
{
	nvs_handle_t handle;
	esp_err_t err;

	random_password(s_ap_password, sizeof(s_ap_password));

	err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
	if (err != ESP_OK)
		return err;

	err = nvs_set_str(handle, "ap_password", s_ap_password);
	if (err == ESP_OK)
		err = nvs_commit(handle);

	nvs_close(handle);
	return err;
}

esp_err_t config_manager_load_ap_password(void)
{
	nvs_handle_t handle;
	esp_err_t err;
	size_t len = sizeof(s_ap_password);

	err = nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle);
	if (err != ESP_OK)
		return err;

	err = nvs_get_str(handle, "ap_password", s_ap_password, &len);
	nvs_close(handle);
	return err;
}

const char *config_manager_get_ap_password(void)
{
	return s_ap_password;
}
```

- [ ] **Step 5: Integrate first-boot generation in `app_main`**

After `nvs_config_load(&cfg)` and before `wifi_manager_init()`:

```c
ESP_ERROR_CHECK(config_manager_load_ap_password());
if (!config_manager_is_ap_password_set()) {
    ESP_ERROR_CHECK(config_manager_generate_ap_password());
}
```

- [ ] **Step 6: Update `wifi_manager.c` to use generated password**

Replace:
```c
const char *password = AP_DEFAULT_PASSWORD;
```
with:
```c
const char *password = config_manager_get_ap_password();
if (password[0] == '\0') {
    ESP_LOGE(TAG, "AP password not set");
    // Do not proceed; lifecycle will show error screen
    return ESP_FAIL;
}
```

Remove the `WIFI_AUTH_OPEN` fallback branch.

- [ ] **Step 7: Commit**

```bash
git add main/config_manager.c main/config_manager.h main/nvs_config.c main/nvs_config.h main/wifi_manager.c main/CMakeLists.txt main/auranode_main.c
git commit -m "feat(config): generate per-device AP password at first boot"
```

---

### Task 4: HTTPS Web Server and Login Auth

**Files:**
- Modify: `main/web_server.c`
- Modify: `main/web_server.h`
- Modify: `main/auranode_main.c`
- Modify: `main/web/index.html`

**Interfaces:**
- Produces: `web_server_start()` now uses HTTPS
- Produces: `/api/login`, `/api/logout`, session cookie `sid`

- [ ] **Step 1: Add session table in `web_server.c`**

```c
#define MAX_SESSIONS 4
#define SESSION_ID_LEN 32

typedef struct {
	char sid[SESSION_ID_LEN + 1];
	uint32_t created_at_ms;
	bool active;
} session_t;

static session_t s_sessions[MAX_SESSIONS];
```

- [ ] **Step 2: Implement session helpers**

```c
static void generate_session_id(char *out, size_t len)
{
	static const char hex[] = "0123456789abcdef";
	for (size_t i = 0; i < len; i++) {
		uint8_t r = esp_random() & 0xff;
		out[i] = hex[r % 16];
	}
	out[len] = '\0';
}

static const char *create_session(void)
{
	for (int i = 0; i < MAX_SESSIONS; i++) {
		if (!s_sessions[i].active) {
			s_sessions[i].active = true;
			generate_session_id(s_sessions[i].sid, SESSION_ID_LEN);
			s_sessions[i].created_at_ms = (uint32_t)(esp_timer_get_time() / 1000ULL);
			return s_sessions[i].sid;
		}
	}
	return NULL;
}

static bool validate_session(const char *sid)
{
	if (sid == NULL || sid[0] == '\0')
		return false;
	for (int i = 0; i < MAX_SESSIONS; i++) {
		if (s_sessions[i].active && strcmp(s_sessions[i].sid, sid) == 0)
			return true;
	}
	return false;
}
```

- [ ] **Step 3: Implement `/api/login` handler**

```c
static esp_err_t api_login_post_handler(httpd_req_t *req)
{
	char buf[POST_BUF_SIZE];
	char password[AP_PASSWORD_LEN];
	if (read_post_body(req, buf, sizeof(buf)) != ESP_OK)
		return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Bad request");

	if (!parse_form_field(buf, "password", password, sizeof(password)))
		return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing password");

	if (strcmp(password, config_manager_get_ap_password()) != 0)
		return httpd_resp_send_err(req, HTTPD_401_UNAUTHORIZED, "Invalid password");

	const char *sid = create_session();
	if (sid == NULL)
		return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Session full");

	httpd_resp_set_hdr(req, "Set-Cookie", "sid=<sid>; Secure; HttpOnly; SameSite=Strict");
	httpd_resp_sendstr(req, "OK");
	return ESP_OK;
}
```

(Use `snprintf` to build the real Set-Cookie header.)

- [ ] **Step 4: Add auth middleware**

```c
static bool is_authenticated(httpd_req_t *req)
{
	char cookie[128];
	if (httpd_req_get_hdr_value_str(req, "Cookie", cookie, sizeof(cookie)) != ESP_OK)
		return false;

	const char *sid_start = strstr(cookie, "sid=");
	if (sid_start == NULL)
		return false;

	sid_start += 4;
	char sid[SESSION_ID_LEN + 1];
	strncpy(sid, sid_start, SESSION_ID_LEN);
	sid[SESSION_ID_LEN] = '\0';
	char *end = strchr(sid, ';');
	if (end)
		*end = '\0';

	return validate_session(sid);
}

static esp_err_t require_auth(httpd_req_t *req)
{
	if (!is_authenticated(req)) {
		return httpd_resp_send_err(req, HTTPD_401_UNAUTHORIZED, "Unauthorized");
	}
	return ESP_OK;
}
```

Call `require_auth()` at the start of `/api/config`, `/api/scan`, `/api/reset`, `/api/reboot`, `/` handlers.

- [ ] **Step 5: Switch to `esp_https_server`**

Replace `httpd_start` with `httpd_ssl_start`:

```c
httpd_ssl_config_t https_cfg = HTTPD_SSL_CONFIG_DEFAULT();
https_cfg.cacert_pem = (const uint8_t *)cert_manager_get_cert_pem();
https_cfg.cacert_len = strlen(cert_manager_get_cert_pem()) + 1;
https_cfg.prvtkey_pem = (const uint8_t *)cert_manager_get_key_pem();
https_cfg.prvtkey_len = strlen(cert_manager_get_key_pem()) + 1;
https_cfg.port_secure = 443;

esp_err_t err = httpd_ssl_start(&s_server, &https_cfg);
```

- [ ] **Step 6: Update `main/auranode_main.c`**

Call `cert_manager_init()` before `web_server_start()`.

- [ ] **Step 7: Add login page to `main/web/index.html`**

Before the main dashboard, add a login form shown when no `sid` cookie:

```html
<div id="login" class="card">
  <h2>Login</h2>
  <form id="login_form">
    <label>Password<input type="password" id="login_password"></label>
    <button type="submit">Login</button>
  </form>
  <div id="login_msg"></div>
</div>
```

Add JS:

```js
async function checkSession(){
  try {
    const r = await fetch('/api/config');
    if (r.status === 401) { showLogin(); return; }
    showDashboard();
    loadConfig();
  } catch(e) { showLogin(); }
}

$('login_form').onsubmit = async e => {
  e.preventDefault();
  const body = new URLSearchParams({password: $('login_password').value});
  const r = await fetch('/api/login', {method:'POST', body});
  if (r.ok) { showDashboard(); loadConfig(); }
  else { $('login_msg').textContent = 'Invalid password'; }
};
```

- [ ] **Step 8: Build and test**

```bash
idf.py build
idf.py -p /dev/ttyUSB0 flash monitor
```

Expected: device serves HTTPS on 443, browser warns about cert, login with AP password works.

- [ ] **Step 9: Commit**

```bash
git add main/web_server.c main/web_server.h main/web/index.html main/auranode_main.c
git commit -m "feat(web): HTTPS-only server with session-based login"
```

---

### Task 5: Rate Limiting

**Files:**
- Modify: `main/web_server.c`
- Modify: `main/web_server.h`

**Interfaces:**
- Produces: `rate_limit_check(httpd_req_t *req)` called by every handler

- [ ] **Step 1: Add rate limit structures**

```c
#define RATE_LIMIT_MAX_CLIENTS 8
#define RATE_LIMIT_WINDOW_MS 10000
#define RATE_LIMIT_MAX_REQUESTS 20

typedef struct {
	uint32_t ip_addr;
	uint32_t window_start_ms;
	uint8_t count;
	bool used;
} rate_limit_entry_t;

static rate_limit_entry_t s_rate_table[RATE_LIMIT_MAX_CLIENTS];
```

- [ ] **Step 2: Implement `rate_limit_check()`**

```c
static bool rate_limit_check(httpd_req_t *req)
{
	struct sockaddr_in addr;
	socklen_t len = sizeof(addr);
	int sockfd = httpd_req_to_sockfd(req);
	if (getpeername(sockfd, (struct sockaddr *)&addr, &len) != 0)
		return true;

	uint32_t ip = addr.sin_addr.s_addr;
	uint32_t now = (uint32_t)(esp_timer_get_time() / 1000ULL);

	int oldest_idx = 0;
	uint32_t oldest_time = UINT32_MAX;

	for (int i = 0; i < RATE_LIMIT_MAX_CLIENTS; i++) {
		if (!s_rate_table[i].used) {
			s_rate_table[i].used = true;
			s_rate_table[i].ip_addr = ip;
			s_rate_table[i].window_start_ms = now;
			s_rate_table[i].count = 1;
			return true;
		}
		if (s_rate_table[i].ip_addr == ip) {
			if (now - s_rate_table[i].window_start_ms > RATE_LIMIT_WINDOW_MS) {
				s_rate_table[i].window_start_ms = now;
				s_rate_table[i].count = 1;
			} else {
				s_rate_table[i].count++;
			}
			return s_rate_table[i].count <= RATE_LIMIT_MAX_REQUESTS;
		}
		if (s_rate_table[i].window_start_ms < oldest_time) {
			oldest_time = s_rate_table[i].window_start_ms;
			oldest_idx = i;
		}
	}

	// Table full: evict oldest
	s_rate_table[oldest_idx].ip_addr = ip;
	s_rate_table[oldest_idx].window_start_ms = now;
	s_rate_table[oldest_idx].count = 1;
	return true;
}
```

- [ ] **Step 3: Call in every handler**

At the top of each handler:

```c
if (!rate_limit_check(req)) {
    httpd_resp_set_status(req, "429 Too Many Requests");
    httpd_resp_sendstr(req, "Rate limited");
    return ESP_OK;
}
```

- [ ] **Step 4: Test**

Rapidly refresh the page more than 20 times in 10 seconds; expect 429.

- [ ] **Step 5: Commit**

```bash
git add main/web_server.c main/web_server.h
git commit -m "feat(web): add per-IP request rate limiting"
```

---

### Task 6: API Config Masking and Logging Cleanup

**Files:**
- Modify: `main/web_server.c`

- [ ] **Step 1: Mask sensitive fields in `api_config_get_handler()`**

Before serializing, set local copies:

```c
char masked_mqtt_pass[sizeof(cfg.mqtt_pass)];
strlcpy(masked_mqtt_pass, cfg.mqtt_pass[0] ? "***" : "", sizeof(masked_mqtt_pass));
```

Use `masked_mqtt_pass` in the JSON template. Do not include `tb_token` (field removed).

- [ ] **Step 2: Remove POST body logging**

Delete:
```c
ESP_LOGI(TAG, "Config POST body: %s", buf);
ESP_LOGI(TAG, "API config POST body: %s", buf);
```

- [ ] **Step 3: Test**

Call `GET /api/config` authenticated and verify passwords/tokens are not returned.
Verify UART logs no longer contain POST bodies.

- [ ] **Step 4: Commit**

```bash
git add main/web_server.c
git commit -m "fix(web): mask secrets in config API and stop logging POST bodies"
```

---

### Task 7: Uplink Refactor - Remove ThingsBoard Mode, Add HTTPS

**Files:**
- Modify: `main/uplink_task.c`
- Modify: `main/uplink_task.h`
- Modify: `main/nvs_config.c`
- Modify: `main/nvs_config.h`
- Modify: `main/web/index.html`
- Modify: `main/web_server.c`

- [ ] **Step 1: Remove `tb_host`/`tb_token` from config**

Already done in Task 3. Update `web_server.c` form parsing to remove `tb_host`/`tb_token` handling.

- [ ] **Step 2: Add HTTP uplink config fields**

In `main/nvs_config.h`:

```c
#define URL_LEN 129

typedef struct {
	...
	char http_url[URL_LEN];
	bool http_insecure;
} auranode_config_t;
```

- [ ] **Step 3: Update `web/index.html` uplink form**

```html
<label>Uplink mode<select name="uplink_mode" id="uplink_mode">
  <option value="none">Off</option>
  <option value="mqtt">MQTT</option>
  <option value="http">HTTP/HTTPS</option>
</select></label>

<div id="mqtt_fields" style="display:none">
  <label>Host<input name="mqtt_host"></label>
  <label>Port<input name="mqtt_port" type="number" value="8883"></label>
  <label>Username<input name="mqtt_user"></label>
  <label>Password<input type="password" name="mqtt_pass"></label>
  <label>Topic<input name="mqtt_topic" value="v1/devices/me/telemetry"></label>
  <label><input type="checkbox" name="mqtt_tls" checked> Use TLS</label>
</div>

<div id="http_fields" style="display:none">
  <label>URL<input name="http_url" placeholder="https://thingsboard.cloud/api/v1/{token}/telemetry"></label>
  <label><input type="checkbox" name="http_insecure"> Skip certificate verification</label>
</div>
```

- [ ] **Step 4: Implement HTTP uplink in `uplink_task.c`**

```c
#include "esp_http_client.h"

extern const uint8_t ca_bundle_pem_start[] asm("_binary_ca_bundle_pem_start");
extern const uint8_t ca_bundle_pem_end[]   asm("_binary_ca_bundle_pem_end");

static void http_publish_telemetry(const sensor_data_t *data)
{
	char payload[128];
	snprintf(payload, sizeof(payload),
		 "{\"co2_ppm\":%u,\"temperature_c\":%.1f,\"rh_pct\":%.1f}",
		 data->co2_ppm, data->temperature_c, data->rh_pct);

	esp_http_client_config_t cfg = {
		.url = s_config.http_url,
		.method = HTTP_METHOD_POST,
		.cert_pem = s_config.http_insecure ? NULL : (const char *)ca_bundle_pem_start,
		.cert_len = s_config.http_insecure ? 0 : (ca_bundle_pem_end - ca_bundle_pem_start),
		.skip_cert_common_name_check = s_config.http_insecure,
		.timeout_ms = 10000,
	};

	esp_http_client_handle_t client = esp_http_client_init(&cfg);
	esp_http_client_set_header(client, "Content-Type", "application/json");
	esp_http_client_set_post_field(client, payload, strlen(payload));

	esp_err_t err = esp_http_client_perform(client);
	if (err == ESP_OK && esp_http_client_get_status_code(client) == 200) {
		update_last_success();
	}

	esp_http_client_cleanup(client);
}
```

- [ ] **Step 5: Update MQTT default to TLS**

```c
if (strcmp(s_config.uplink_mode, "mqtt") == 0) {
    mqtt_cfg->broker.address.hostname = s_config.mqtt_host;
    mqtt_cfg->broker.address.port = s_config.mqtt_port;
    mqtt_cfg->broker.address.transport = s_config.mqtt_port == 8883
        ? MQTT_TRANSPORT_OVER_SSL : MQTT_TRANSPORT_OVER_TCP;
    mqtt_cfg->credentials.username = s_config.mqtt_user;
    mqtt_cfg->credentials.authentication.password = s_config.mqtt_pass;
    mqtt_cfg->broker.verification.certificate = (const char *)ca_bundle_pem_start;
    mqtt_cfg->broker.verification.certificate_len = ca_bundle_pem_end - ca_bundle_pem_start;
}
```

- [ ] **Step 6: Build and test**

Configure HTTP URL pointing to a test endpoint, verify telemetry arrives.

- [ ] **Step 7: Commit**

```bash
git add main/uplink_task.c main/uplink_task.h main/nvs_config.c main/nvs_config.h main/web/index.html main/web_server.c
git commit -m "feat(uplink): replace thingsboard mode with mqtt/http, default to TLS/HTTPS"
```

---

### Task 8: NVS Encryption and Factory Reset

**Files:**
- Modify: `sdkconfig`
- Modify: `main/system_commands.c`
- Modify: `main/nvs_config.c`

- [ ] **Step 1: Enable NVS encryption in `sdkconfig`**

Set:
```
CONFIG_NVS_ENCRYPTION=y
```

- [ ] **Step 2: Update `nvs_config_init()`**

If `CONFIG_NVS_ENCRYPTION` is enabled and no key exists, use `nvs_flash_generate_keys()` or derive from eFuse. For P0 with Flash Encryption enabled, NVS encryption uses the same flash encryption key automatically.

```c
#ifdef CONFIG_NVS_ENCRYPTION
	nvs_sec_cfg_t sec_cfg;
	esp_err_t err = nvs_flash_read_security_cfg(NULL, &sec_cfg);
	if (err != ESP_OK) {
		err = nvs_flash_generate_keys(NULL, &sec_cfg);
		if (err != ESP_OK) return err;
	}
	err = nvs_flash_secure_init(&sec_cfg);
#else
	esp_err_t err = nvs_flash_init();
#endif
```

- [ ] **Step 3: Secure factory reset**

In `main/system_commands.c`:

```c
esp_err_t system_commands_factory_reset(void)
{
	esp_err_t err = nvs_flash_erase_partition("nvs");
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "Failed to erase NVS: %s", esp_err_to_name(err));
		return err;
	}
	esp_restart();
	return ESP_OK;
}
```

- [ ] **Step 4: Test**

Configure WiFi and MQTT, trigger factory reset, verify after reboot all settings are gone.

- [ ] **Step 5: Commit**

```bash
git add sdkconfig main/nvs_config.c main/system_commands.c
git commit -m "feat(nvs): enable NVS encryption and secure factory reset"
```

---

### Task 9: Flash Encryption + Secure Boot Release Script

**Files:**
- Create: `tools/release_build.sh`
- Create: `tools/.gitignore`

- [ ] **Step 1: Implement `tools/release_build.sh`**

```bash
#!/bin/bash
set -e

KEY_DIR="${KEY_DIR:-$(pwd)/keys}"
mkdir -p "$KEY_DIR"

source ~/.espressif/tools/activate_idf_v6.0.2.sh
idf.py set-target esp32c3

# Generate keys if missing
if [ ! -f "$KEY_DIR/flash_encryption_key.bin" ]; then
    espsecure.py generate_flash_encryption_key "$KEY_DIR/flash_encryption_key.bin"
    echo "Generated flash encryption key: $KEY_DIR/flash_encryption_key.bin"
fi

if [ ! -f "$KEY_DIR/secure_boot_signing_key.pem" ]; then
    espsecure.py generate_signing_key "$KEY_DIR/secure_boot_signing_key.pem"
    echo "Generated secure boot signing key: $KEY_DIR/secure_boot_signing_key.pem"
fi

# Enable security options via sdkconfig (or use sdkconfig.defaults)
idf.py menuconfig  # Document manual step, or use sdkconfig.defaults.release

# Build
idf.py build

# Sign and encrypt binaries
echo "Release build complete. Flash with:"
echo "  esptool.py --port PORT write_flash 0x0 build/auranode.bin"
```

For full automation, create `sdkconfig.defaults.release`:

```
CONFIG_SECURE_BOOT=y
CONFIG_SECURE_BOOT_V2_ENABLED=y
CONFIG_SECURE_FLASH_ENC_ENABLED=y
```

- [ ] **Step 2: Add `tools/.gitignore`**

```
keys/
```

- [ ] **Step 3: Document usage in design or README**

Add to `docs/superpowers/specs/2026-07-06-security-hardening-design.md` or `CLAUDE.md`:

```
Release build:
  KEY_DIR=/secure/path/to/keys ./tools/release_build.sh
```

- [ ] **Step 4: Commit**

```bash
git add tools/release_build.sh tools/.gitignore sdkconfig.defaults.release
git commit -m "feat(release): add Flash Encryption + Secure Boot release script"
```

---

### Task 10: OLED Setup Page HTTPS URLs

**Files:**
- Modify: `main/display_pages.c`

- [ ] **Step 1: Update AP mode setup page**

Replace line 5 `auranode-XXXX.local` with `https://192.168.4.1`.

Current code at lines 273-277:
```c
snprintf(hostname, sizeof(hostname), "%s.local", net->ap_ssid);
string_utf8_safe_copy(line, hostname, sizeof(line));
string_utf8_truncate_width(line, line, sizeof(line), &u8g2,
                           OLED_WIDTH - 2 * BODY_MARGIN);
u8g2_DrawStr(&u8g2, 4, BODY_LINE_5, line);
```

Change to:
```c
u8g2_DrawStr(&u8g2, 4, BODY_LINE_5, "https://192.168.4.1");
```

- [ ] **Step 2: Update STA mode setup page**

Current code at lines 258-262:
```c
snprintf(hostname, sizeof(hostname), "%s.local", net->ap_ssid);
string_utf8_safe_copy(line, hostname, sizeof(line));
string_utf8_truncate_width(line, line, sizeof(line), &u8g2,
                           OLED_WIDTH - 2 * BODY_MARGIN);
u8g2_DrawStr(&u8g2, 4, BODY_LINE_4, line);
```

Change to:
```c
u8g2_DrawStr(&u8g2, 4, BODY_LINE_4, "https://");
snprintf(hostname, sizeof(hostname), "%s.local", net->ap_ssid);
string_utf8_safe_copy(line, hostname, sizeof(line));
string_utf8_truncate_width(line, line, sizeof(line), &u8g2,
                           OLED_WIDTH - 2 * BODY_MARGIN);
u8g2_DrawStr(&u8g2, 4, BODY_LINE_5, line);
```

- [ ] **Step 3: Build and visually verify**

- [ ] **Step 4: Commit**

```bash
git add main/display_pages.c
git commit -m "feat(display): show HTTPS URLs on setup page"
```

---

### Task 11: Stability Fixes

**Files:**
- Modify: `main/lifecycle.c`
- Modify: `main/wifi_manager.c`
- Modify: `main/string_utils.c`
- Modify: `main/web_server.c`

- [ ] **Step 1: Fix lifecycle deadlock**

In `main/lifecycle.c`, release mutex before WiFi stop:

```c
static void phase_timer_callback(void *arg)
{
    (void)arg;

    xSemaphoreTake(g_phase_mutex, portMAX_DELAY);
    lifecycle_phase_t phase = g_current_phase;
    xSemaphoreGive(g_phase_mutex);

    if (phase == PHASE_BOOT_CONFIG) {
        wifi_manager_stop_ap();
        wifi_manager_stop_sta();

        xSemaphoreTake(g_phase_mutex, portMAX_DELAY);
        g_current_phase = PHASE_NORMAL;
        xSemaphoreGive(g_phase_mutex);
    }
}
```

- [ ] **Step 2: Fix no-STA reboot loop**

In `main/wifi_manager.c`:

```c
} else if (mode == WIFI_MODE_APSTA) {
    ESP_ERROR_CHECK(esp_wifi_stop());
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());

    if (s_sta_configured) {
        esp_err_t err = esp_wifi_connect();
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "STA connect failed: %s", esp_err_to_name(err));
        }
    }
}
```

- [ ] **Step 3: `memcpy` -> `memmove`**

In `main/string_utils.c` line 21:
```c
memmove(out, in, len);
```

- [ ] **Step 4: Fix `parse_form_field` zero-length buffer**

In `main/web_server.c`:
```c
if (out_len == 0)
    return false;
```

- [ ] **Step 5: Complete JSON escaping**

In `main/web_server.c` `json_escape()`:
```c
if (c == '"' || c == '\\' || c == '\b' || c == '\f' ||
    c == '\n' || c == '\r' || c == '\t' || c < 0x20) {
    // handle escape
}
```

- [ ] **Step 6: Test**

- Run firmware, verify no deadlock after 3-minute boot timer.
- Verify fresh device without STA credentials does not reboot loop.
- Test JSON endpoint with special characters.

- [ ] **Step 7: Commit**

```bash
git add main/lifecycle.c main/wifi_manager.c main/string_utils.c main/web_server.c
git commit -m "fix(stability): deadlock, reboot loop, memcpy overlap, JSON escaping"
```

---

### Task 12: Final Integration and Regression Test

**Files:**
- All of the above

- [ ] **Step 1: Full clean build**

```bash
idf.py fullclean
idf.py set-target esp32c3
idf.py build
```

- [ ] **Step 2: Flash and test scenarios**

1. Fresh device: AP password generated, OLED shows it, HTTPS works, login works.
2. Configure WiFi via HTTPS, device joins STA, uplink sends telemetry via HTTPS.
3. Factory reset wipes config.
4. Rate limit triggers after 20 rapid requests.
5. `strings build/auranode.bin` does not contain `openair123`.

- [ ] **Step 3: Update knowledge base**

Update `docs/knowledge-base/architecture-and-apis.md` and `CLAUDE.md` to reflect:
- HTTPS-only web server
- New uplink modes
- NVS encryption
- Release script

- [ ] **Step 4: Final commit**

```bash
git add docs/knowledge-base/ CLAUDE.md
git commit -m "docs: update knowledge base with security hardening changes"
```

---

## Spec Coverage Check

| Spec Section | Implementing Task |
|--------------|-------------------|
| 3.1 HTTPS only | Task 4 |
| 3.2 Build-time cert | Task 1, 2 |
| 3.3 Auth | Task 3, 4 |
| 3.4 Rate limiting | Task 5 |
| 3.5 API masking/logging | Task 6 |
| 3.6 OLED URLs | Task 10 |
| 4.1 AP password | Task 3 |
| 4.3 Empty password protection | Task 3 |
| 5.1 NVS encryption | Task 8 |
| 5.2 Factory reset | Task 8 |
| 5.3 Flash enc / Secure Boot | Task 9 |
| 6 Uplink refactor | Task 7 |
| 7 Stability fixes | Task 11 |

---

## Execution Options

**Plan complete and saved to `docs/superpowers/plans/2026-07-06-security-hardening-plan.md`.**

Two execution options:

1. **Subagent-Driven (recommended)** - Dispatch a fresh subagent per task, review between tasks, fast iteration.
2. **Inline Execution** - Execute tasks in this session using `superpowers:executing-plans`, batch execution with checkpoints.

Which approach would you like?
