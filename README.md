# AuraNode 空气质量监测节点 / AuraNode Air Quality Monitor

**中文** | **English**

AuraNode 是一款基于 ESP32-C3 的室内空气质量监测设备，可实时测量二氧化碳（CO₂）、温度和湿度，并通过 1.3 英寸 OLED 屏幕与网页控制台展示数据。

AuraNode is an ESP32-C3 based indoor air-quality monitor that measures CO₂, temperature, and humidity in real time, displaying the data on a 1.3" OLED screen and a web dashboard.

---

## 目录 / Table of Contents

- [快速入门 / Quick Start](#快速入门--quick-start)
- [包装清单 / What's in the Box](#包装清单--whats-in-the-box)
- [功能特点 / Features](#功能特点--features)
- [OLED 屏幕说明 / OLED Screen](#oled-屏幕说明--oled-screen)
- [网页控制台 / Web Dashboard](#网页控制台--web-dashboard)
- [配置 Wi-Fi / Configure Wi-Fi](#配置-wi-fi--configure-wi-fi)
- [数据上报 / Telemetry Uplink](#数据上报--telemetry-uplink)
- [恢复出厂设置 / Factory Reset](#恢复出厂设置--factory-reset)
- [常见问题 / Troubleshooting](#常见问题--troubleshooting)
- [技术规格 / Technical Specifications](#技术规格--technical-specifications)
- [安全与合规 / Safety & Compliance](#安全与合规--safety--compliance)

---

## 快速入门 / Quick Start

### 中文

1. 接通 5 V 电源，设备开始启动。
2. 等待 OLED 屏幕亮起，屏幕会显示设备名称，例如 `auranode-3F2A`。
3. 用手机或电脑连接设备的 Wi-Fi 接入点（AP）：
   - **SSID**：`auranode-XXXX`（后四位为设备 MAC 地址末尾）
   - **密码**：设备标签或 OLED「设置」页面上印刷的 8 位密码，例如 `AAAA1234`
4. 打开浏览器，访问：
   - `https://192.168.4.1`
   - 或 `https://auranode-XXXX.local`
5. 首次访问会出现证书安全提示，请选择「继续访问」/「高级 → 继续」。设备使用自签名证书，这是正常现象。
6. 使用 AP 密码登录网页控制台。
7. 在「网络设置」中输入你的家庭/办公室 Wi-Fi 名称和密码，保存后设备会自动连接。
8. （可选）在「数据上报」中配置 MQTT 或 HTTP 服务器，将数据发送到云平台。

### English

1. Power the device with a 5 V supply. It will begin booting.
2. Wait for the OLED screen to light up; it shows the device name, e.g. `auranode-3F2A`.
3. Connect your phone or computer to the device's Wi-Fi access point:
   - **SSID**: `auranode-XXXX` (last bytes of the factory MAC address)
   - **Password**: the 8-character password printed on the device label or the OLED **Setup** page, e.g. `AAAA1234`
4. Open a browser and go to:
   - `https://192.168.4.1`
   - or `https://auranode-XXXX.local`
5. On first visit you will see a certificate warning. Choose **Proceed** / **Advanced → Continue**. This is expected because the device uses a self-signed certificate.
6. Log in to the web dashboard using the AP password.
7. Enter your home/office Wi-Fi SSID and password under **Network Settings**, then save. The device will connect automatically.
8. (Optional) Configure an MQTT or HTTP server under **Telemetry** to push data to a cloud platform.

---

## 包装清单 / What's in the Box

### 中文

- AuraNode 主机 × 1
- 1.3 英寸 OLED 显示屏（已连接或随附） × 1
- SCD41 CO₂/温湿度传感器模块（已连接或随附） × 1
- 电源线（请根据实际包装确认接口） × 1

> 注：部分版本为整机发货，传感器与屏幕已组装；DIY 版本可能需要自行连接 I²C 线缆。

### English

- AuraNode main unit × 1
- 1.3" OLED display (pre-connected or included) × 1
- SCD41 CO₂/temperature/humidity sensor module (pre-connected or included) × 1
- Power cable (confirm connector type in your package) × 1

> Note: Some variants ship fully assembled; DIY kits may require connecting the I²C cables yourself.

---

## 功能特点 / Features

### 中文

- 高精度 Sensirion SCD41 传感器，测量 CO₂、温度、湿度。
- 1.3 英寸 128×64 单色 OLED 屏幕，多页面循环显示。
- 内置 Wi-Fi 接入点 + 站点模式，手机/电脑即可配置。
- 加密网页控制台（HTTPS），无需安装 App。
- 支持 mDNS，可通过 `auranode-XXXX.local` 访问。
- 可选 MQTT/HTTP 数据上报，接入 Home Assistant、Node-RED、私有云平台等。
- 工厂复位按钮/指令，一键清除用户配置。
- 固件支持安全启动与 Flash 加密（正式版）。

### English

- High-accuracy Sensirion SCD41 sensor measures CO₂, temperature, and humidity.
- 1.3" 128×64 monochrome OLED with multiple rotating pages.
- Built-in Wi-Fi AP + STA mode; configure from any phone or computer.
- Encrypted web dashboard (HTTPS); no app installation required.
- mDNS support: access the device at `auranode-XXXX.local`.
- Optional MQTT/HTTP telemetry for Home Assistant, Node-RED, private cloud, etc.
- Factory reset button/command to wipe user settings.
- Secure Boot and Flash Encryption support (release builds).

---

## OLED 屏幕说明 / OLED Screen

### 中文

屏幕会在多个页面之间切换，展示不同信息：

| 页面 | 显示内容 |
|------|----------|
| **首页 Home** | 当前 CO₂（ppm）、温度（°C）、湿度（%RH），以及 Wi-Fi 状态和传感器故障提示。 |
| **网络 Network** | Wi-Fi 连接状态、信号强度（RSSI）、IP 地址。 |
| **设置 Setup** | 设备 AP 名称、AP 密码、MAC 地址，以及连接方法提示。 |
| **数据链路 Data Link** | MQTT/HTTP 上报状态，以及最近一次错误信息（如果有）。 |
| **传感器错误 Sensor Error** | 当 SCD41 传感器读取失败时显示，提示检查接线。 |

> 提示：如果首页出现感叹号或「Sensor Error」页面，请检查传感器 I²C 接线是否松动。

### English

The display rotates through several pages:

| Page | Content |
|------|---------|
| **Home** | Current CO₂ (ppm), temperature (°C), humidity (%RH), Wi-Fi status, and sensor fault indicator. |
| **Network** | Wi-Fi connection state, signal strength (RSSI), and IP address. |
| **Setup** | Device AP name, AP password, MAC address, and connection instructions. |
| **Data Link** | MQTT/HTTP uplink state and the last error message, if any. |
| **Sensor Error** | Shown when the SCD41 sensor cannot be read; check the wiring. |

> Tip: If the Home page shows an alert symbol or the **Sensor Error** page appears, check that the sensor I²C cable is firmly connected.

---

## 网页控制台 / Web Dashboard

### 中文

 AuraNode 内置一个单页 HTTPS 控制台，所有配置均通过浏览器完成。

- **登录页面**：输入 AP 密码（与 Wi-Fi 接入点密码相同）。
- **仪表盘**：实时查看 CO₂、温度、湿度。
- **网络设置**：选择并连接到你的 2.4 GHz Wi-Fi 网络。
- **数据上报**：设置 MQTT 或 HTTP 接收端。
- **系统设置**：修改管理员密码、恢复出厂设置、重启设备。

> 注意：每次修改网络或上报设置后，设备可能需要几秒钟重新连接。

### English

AuraNode runs a single-page HTTPS dashboard; all configuration is done through the browser.

- **Login**: enter the AP password (same as the Wi-Fi access-point password).
- **Dashboard**: view live CO₂, temperature, and humidity readings.
- **Network Settings**: connect the device to your 2.4 GHz Wi-Fi network.
- **Telemetry**: configure an MQTT or HTTP receiver.
- **System Settings**: change the admin password, factory reset, or reboot.

> Note: After changing network or telemetry settings, the device may take a few seconds to reconnect.

---

## 配置 Wi-Fi / Configure Wi-Fi

### 中文

1. 连接设备 AP 并登录控制台（见「快速入门」）。
2. 进入「网络设置」。
3. 输入你的 2.4 GHz Wi-Fi 名称（SSID）和密码。
4. 点击保存。
5. 设备会尝试连接该 Wi-Fi。成功后，OLED「网络」页面会显示 IP 地址。
6. 如果你的手机/电脑断开了设备 AP，可以重新连接同一局域网后，通过 `https://auranode-XXXX.local` 或 IP 地址访问控制台。

> 设备启动后 3 分钟内若没有任何客户端连接 AP 且未成功连上配置好的 Wi-Fi，AP 会自动关闭以节省功耗。如需重新配网，可重启设备后再次连接 AP。

### English

1. Connect to the device AP and log in to the dashboard (see **Quick Start**).
2. Go to **Network Settings**.
3. Enter your 2.4 GHz Wi-Fi SSID and password.
4. Click **Save**.
5. The device will try to join that Wi-Fi. When successful, the OLED **Network** page shows the IP address.
6. If your phone/computer disconnects from the device AP, rejoin the same local network and visit the dashboard at `https://auranode-XXXX.local` or its IP address.

> If no client connects to the AP and no STA connection succeeds within 3 minutes of boot, the AP turns off to save power. To reconfigure Wi-Fi, reboot the device and connect to its AP again.

---

## 数据上报 / Telemetry Uplink

### 中文

AuraNode 支持三种上报模式，可在网页控制台「数据上报」中切换：

- **关闭（none）**：不上报，仅本地显示和 Web 查看。
- **MQTT**：将 JSON 格式的传感器数据发布到指定的 MQTT Broker。
  - 端口 8883 或 443 会自动启用 TLS。
  - 需要填写主机、端口、用户名、密码和主题（topic）。
- **HTTP**：将数据 POST 到指定的 HTTP/HTTPS 地址。
  - 可配置 URL 与是否跳过证书验证（仅测试环境建议开启）。

典型 MQTT 主题示例：`auranode/3F2A/sensors`
典型 JSON 负载示例：

```json
{
  "co2": 850,
  "temperature": 24.5,
  "humidity": 52.3
}
```

> 提示：MQTT 客户端 ID 与设备 AP 名称默认相同（`auranode-XXXX`），但可以在设置中单独修改，不影响 AP 名称或 mDNS 主机名。

### English

AuraNode supports three telemetry modes, selectable in the dashboard under **Telemetry**:

- **None**: no uplink; data is only shown locally and in the web dashboard.
- **MQTT**: publishes JSON sensor readings to an MQTT broker.
  - Ports 8883 and 443 automatically enable TLS.
  - Requires host, port, username, password, and topic.
- **HTTP**: POSTs data to an HTTP/HTTPS endpoint.
  - You can set the URL and choose whether to skip certificate verification (recommended for testing only).

Example MQTT topic: `auranode/3F2A/sensors`
Example JSON payload:

```json
{
  "co2": 850,
  "temperature": 24.5,
  "humidity": 52.3
}
```

> Tip: The MQTT client ID defaults to the device AP name (`auranode-XXXX`) but can be changed separately; it does not affect the AP name or mDNS hostname.

---

## 恢复出厂设置 / Factory Reset

### 中文

恢复出厂设置会清除所有用户配置，包括 Wi-Fi 密码、MQTT/HTTP 设置和管理员密码，但不会影响设备固件和内置证书。

**通过网页控制台**：
1. 登录 `https://192.168.4.1` 或 `https://auranode-XXXX.local`。
2. 进入「系统设置」→「恢复出厂设置」。
3. 确认后设备会自动重启，AP 密码保持不变（存储在设备安全区）。

**通过硬件按钮**（如果你的版本支持）：
- 按住复位/配置按钮 5 秒以上，直到屏幕提示 Factory Reset。

### English

A factory reset erases all user configuration, including Wi-Fi credentials, MQTT/HTTP settings, and the admin password. Firmware and built-in certificates are not affected.

**Via the web dashboard**:
1. Log in at `https://192.168.4.1` or `https://auranode-XXXX.local`.
2. Go to **System Settings → Factory Reset**.
3. Confirm; the device will reboot. The AP password stays the same (stored in the device secure area).

**Via hardware button** (if your variant has one):
- Hold the reset/config button for more than 5 seconds until the screen shows Factory Reset.

---

## 常见问题 / Troubleshooting

### 中文

| 问题 | 可能原因 | 解决方法 |
|------|----------|----------|
| 屏幕不亮 | 未通电或电源不足 | 检查 5 V 电源，更换数据线/适配器。 |
| 搜索不到 AP `auranode-XXXX` | 设备已关闭 AP 节能模式，或距离过远 | 重启设备，在 3 分钟内连接。 |
| 浏览器提示证书不安全 | 设备使用自签名证书 | 点击「高级 → 继续访问」或手动信任证书。 |
| 登录后无法保存 Wi-Fi | SSID 或密码错误，或 5 GHz 网络 | AuraNode 仅支持 2.4 GHz Wi-Fi，请确认频段。 |
| CO₂ 读数为 0 或不更新 | 传感器未就绪或接线松动 | 等待 1–2 分钟预热，检查 SCD41 I²C 接线。 |
| MQTT 无法连接 | 主机/端口/凭证错误，或 TLS 配置问题 | 检查 MQTT Broker 地址，确认端口是否需要 TLS。 |
| OLED 显示 Sensor Error | SCD41 通信失败 | 检查 GPIO8（SDA）/GPIO9（SCL）接线。 |

### English

| Symptom | Likely Cause | Solution |
|---------|--------------|----------|
| Screen stays dark | No power or insufficient power | Check the 5 V supply; try a different cable/adapter. |
| Cannot find AP `auranode-XXXX` | AP has timed out for power saving, or out of range | Reboot the device and connect within 3 minutes. |
| Browser warns about certificate | Device uses a self-signed certificate | Click **Advanced → Proceed** or manually trust the certificate. |
| Cannot save Wi-Fi after login | Wrong SSID/password, or 5 GHz network | AuraNode supports 2.4 GHz Wi-Fi only. |
| CO₂ reads 0 or does not update | Sensor not ready or loose wiring | Wait 1–2 minutes for warm-up; check SCD41 I²C wiring. |
| MQTT will not connect | Wrong host/port/credentials, or TLS mismatch | Verify the MQTT broker address and whether TLS is required. |
| OLED shows Sensor Error | SCD41 communication failed | Check GPIO8 (SDA) / GPIO9 (SCL) wiring. |

---

## 技术规格 / Technical Specifications

### 中文

| 项目 | 规格 |
|------|------|
| 主控 | ESP32-C3（RISC-V，单核） |
| 传感器 | Sensirion SCD41（CO₂、温度、相对湿度） |
| 测量范围 | CO₂：400–5000 ppm；温度：-10 ~ 60 °C；湿度：0–95 %RH |
| 屏幕 | 1.3" SH1106 OLED，128×64 像素，单色 |
| 通信接口 | I²C（SDA=GPIO8，SCL=GPIO9） |
| 无线网络 | 802.11 b/g/n，2.4 GHz，AP+STA 模式 |
| 网页服务 | HTTPS，端口 443，mDNS 发现 |
| 数据协议 | MQTT（端口 1883/8883/443）或 HTTP/HTTPS |
| 电源 | 5 V（请按实际接口供电） |
| 安全特性 | 自签名 HTTPS 证书、NVS 加密、安全启动与 Flash 加密（正式版） |

### English

| Item | Specification |
|------|---------------|
| MCU | ESP32-C3 (RISC-V, single-core) |
| Sensor | Sensirion SCD41 (CO₂, temperature, relative humidity) |
| Range | CO₂: 400–5000 ppm; temperature: -10 ~ 60 °C; humidity: 0–95 %RH |
| Display | 1.3" SH1106 OLED, 128×64 pixels, monochrome |
| Interface | I²C (SDA=GPIO8, SCL=GPIO9) |
| Wireless | 802.11 b/g/n, 2.4 GHz, AP+STA mode |
| Web service | HTTPS on port 443, mDNS discovery |
| Data protocol | MQTT (ports 1883/8883/443) or HTTP/HTTPS |
| Power | 5 V (use the connector supplied with your unit) |
| Security | Self-signed HTTPS certificate, NVS encryption, Secure Boot & Flash Encryption (release builds) |

---

## 安全与合规 / Safety & Compliance

### 中文

- 请使用符合当地标准的 5 V 电源适配器，避免过压或反接。
- 设备仅供室内使用，避免长时间暴露在高湿度、腐蚀性气体或极端温度环境中。
- 自签名 HTTPS 证书用于本地加密通信；在首次访问时浏览器会提示风险，属于正常现象。
- 正式版固件启用安全启动（Secure Boot V2）和 Flash 加密，防止固件被篡改。
- 用户配置存储在加密的 NVS 分区中；恢复出厂设置会完整擦除该分区。
- CO₂ 读数仅供参考，不作为医疗或工业安全认证依据。

### English

- Use a locally certified 5 V power adapter; avoid over-voltage or reverse polarity.
- Indoor use only; do not expose the device to high humidity, corrosive gases, or extreme temperatures for long periods.
- The self-signed HTTPS certificate encrypts local communication; browser warnings on first access are normal.
- Release firmware enables Secure Boot V2 and Flash Encryption to prevent tampering.
- User configuration is stored in an encrypted NVS partition; factory reset fully erases it.
- CO₂ readings are for reference only and are not a medical or industrial safety certification.

---

## 开发者与编译安装 / Developers & Build Instructions

如果你是开发者，需要编译、刷写或二次开发固件，请参阅：

> **See `BUILD_INSTALL.md` and `CLAUDE.md` for build, flash, and development instructions.**
