# AuraNode 安全加固设计文档

**日期：** 2026-07-06  
**范围：** P0 阶段安全加固，使固件达到可对外销售的最小安全基线  
**基线假设：** 设备部署在受信任网络中，浏览器首次访问 HTTPS 自签名证书时需手动接受警告

---

## 1. 目标

解决安全审计中发现的 Critical/High 级别问题，使 AuraNode 固件在功能、凭据管理、网络传输三方面达到产品销售的基本门槛。

---

## 2. 安全模型

- AP 密码是最高凭据，同时作为 Web 管理员密码
- Web 管理全部走 HTTPS
- 上行遥测根据模式走 MQTTS 或 HTTPS
- 凭据加密存储于 NVS
- 固件和 NVS 启用 Flash 加密 + Secure Boot

---

## 3. Web 服务器安全

### 3.1 HTTPS 服务器

- **仅启动 HTTPS 443**，完全关闭 HTTP 80，不做 301 跳转（节省资源）
- 用户必须手动输入 `https://` 前缀
- 证书在 **CMake 构建时** 由 Python 脚本生成，通过 NVS 分区镜像烧录
- 首次启动无需运行 mbedTLS 生成证书，节省运行时内存
- 证书 CN 使用默认主机名（如 `auranode-default.local`）

### 3.2 证书生成与烧录流程

```bash
# CMake 调用
python3 tools/generate_device_cert.py \
    --hostname auranode-default.local \
    --validity 3650 \
    --out-cert build/device_cert.pem \
    --out-key build/device_key.pem

# 生成 NVS 分区镜像
python3 tools/build_nvs_with_cert.py \
    --cert build/device_cert.pem \
    --key build/device_key.pem \
    --out build/nvs_config.bin
```

固件启动时从 NVS 读取 `device_cert` 和 `device_key`，启动 `esp_https_server`。

### 3.3 认证

- 用户名固定为 `admin`
- 密码 = AP 密码（从 NVS 读取）
- 前端提供登录页，POST `/api/login` 校验密码
- 登录成功后设置 session cookie：
  ```
  Set-Cookie: sid=<random>; Secure; HttpOnly; SameSite=Strict
  ```
- Session ID 用 `esp_random()` 生成，保存在内存哈希表中（重启后需重新登录）
- 所有 API 端点校验 session cookie，未登录返回 401
- `/` 静态页面也要求登录

### 3.4 请求限速

- 应用于所有 HTTPS 端点
- 每客户端 IP 10 秒内最多 20 个请求
- 超过返回 `429 Too Many Requests`
- 使用固定大小的客户端表（建议 8 条目），LRU 淘汰
- 表静态分配，避免运行时 malloc

### 3.5 API 脱敏

- `GET /api/config` 对 `mqtt_pass` 等敏感字段返回 `"***"`
- 删除 `ESP_LOGI` 打印 POST body 的日志
- 取消 `thingsboard` 模式后，配置中不再保留 `tb_host`/`tb_token`；迁移旧配置到 HTTP URL 或 generic MQTT

### 3.6 OLED 访问提示

**AP 模式 setup 页：**

```
Setup
WiFi: auranode-7a3f
Pass: xxxxxxxxx
IP: 192.168.4.1
https://192.168.4.1
```

**STA 模式 setup 页：**

```
Setup
Open in browser:
STA IP: 192.168.1.45
https://
auranode-7a3f.local
```

---

## 4. AP 密码与身份

### 4.1 AP 密码生成

- 首次启动时调用 `esp_random()` 生成 10-12 位密码
- 字符集排除易混淆字符：`0/O`、`1/l/I`
- 存入 NVS key `ap_password`
- 显示在 OLED setup 页面
- Web 管理页提供「重置 AP 密码」功能（生成新随机密码并保存）

### 4.2 AP SSID

- 维持现有 `auranode-%02X%02X`（基于 MAC 后两位）
- P1/P2 再考虑可配置或哈希化

### 4.3 空密码保护

- 如果 AP 密码为空，OLED 显示错误信息，不进入主程序
- 删除 `WIFI_AUTH_OPEN` 回退路径

---

## 5. NVS 与 Flash 安全

### 5.1 NVS 加密

- 启用 `CONFIG_NVS_ENCRYPTION=y`
- 配合 Flash 加密使用

### 5.2 工厂重置

```c
nvs_flash_erase_partition("nvs");
esp_restart();
```

### 5.3 Flash 加密 + Secure Boot

- 提供 `tools/release_build.sh` 脚本
- 自动生成/检查 `flash_encryption_key.bin` 和 `secure_boot_signing_key.pem`
- 修改 sdkconfig 启用相关选项
- 构建并输出烧录命令
- 密钥离线保存，不上传 git

---

## 6. 上行遥测

### 6.1 模式

| 模式 | 协议 | 默认安全 |
|------|------|---------|
| `none` | 关闭 | — |
| `mqtt` | MQTT | TLS 8883 |
| `http` | HTTP/HTTPS | HTTPS |

**取消 `thingsboard` 专用模式**，ThingsBoard 通过 HTTP 或 generic MQTT 支持。

### 6.2 MQTT 模式

- host / port / username / password / topic
- port 8883 或用户勾选 TLS 时走 MQTTS
- 使用全局 CA bundle

### 6.3 HTTP 模式

- URL，支持 `http://` 和 `https://`
- Token 可直接写在 URL 中，例如 `https://thingsboard.cloud/api/v1/<token>/telemetry`
- `insecure` 选项跳过 HTTPS 证书验证（仅用于测试或自签名证书）

### 6.4 证书库

```
./certs/
├── isrg_root_x1.pem
├── dst_root_ca_x3.pem
├── digicert_global_root.pem
└── ...
```

CMake 构建时合并所有 `.pem` 为 `ca_bundle.pem`，通过 `target_add_binary_data` 嵌入。mbedTLS 会自动从 bundle 中匹配服务器证书链的根 CA。

### 6.5 数据格式

保持现有 JSON：

```json
{"co2_ppm":400,"temperature_c":25.0,"rh_pct":60.0}
```

---

## 7. 稳定性修复

### 7.1 死锁

- `lifecycle.c` 的 `phase_timer_callback` 在调用 WiFi stop API 前释放 `g_phase_mutex`
- 或把 WiFi 停止操作放到单独任务/工作队列

### 7.2 无 STA 凭据重启循环

- `wifi_manager_stop_ap()` 中仅在确认有 STA 凭据时才调用 `esp_wifi_connect()`
- 将 `ESP_ERROR_CHECK` 改为错误日志处理

### 7.3 内存安全

- `string_utils.c`：`memcpy` 改为 `memmove`
- `web_server.c`：`parse_form_field` 增加 `out_len == 0` 保护
- `web_server.c`：`json_escape` 完整转义控制字符

---

## 8. 不在 P0 范围内

- CSRF Token：通过 `SameSite=Strict` cookie 基本覆盖
- 暴力破解限速：已做请求限速，登录错误锁定本次跳过
- AP SSID 哈希化：P1/P2 再考虑
- 自定义 CA 上传：P1 支持
- 云端管理：P1/P2 再评估

---

## 9. 产品说明要求

产品标签和文档必须包含：

```
管理地址：https://auranode-XXXX.local
或 https://192.168.4.1（AP 模式）
首次访问需忽略证书警告
请部署在受信任网络中
```

---

## 10. 验收标准

- [ ] `strings firmware.bin` 看不到 `openair123` 或默认 AP 密码
- [ ] 访问 `http://` 不响应或浏览器无法建立非安全连接
- [ ] `GET /api/config` 不返回真实 Token/密码
- [ ] UART 日志不包含 `wifi_pass`/`mqtt_pass`/`tb_token`
- [ ] MQTT/HTTP 默认走 TLS/HTTPS
- [ ] 工厂重置后 NVS 分区被擦除
- [ ] Flash 加密 + Secure Boot release 脚本可运行
- [ ] 无 STA 凭据时不会进入重启循环
- [ ] 生命周期定时器不会死锁
- [ ] JSON 输出对控制字符安全
