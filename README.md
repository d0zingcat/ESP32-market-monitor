# market-monitor-RLCD

Waveshare ESP32-S3-RLCD-4.2 行情桌面屏：实时显示 BTC/USDT、上证指数、时间、室内温湿度、室外天气。

## 效果

```
  14:32  周六  2024-01-20          ☁ 8°C  SHANGHAI  Cloudy
  IN 22.4°C  61%RH
──────────────────────────────────────────────────────────
  BTC / USDT                │  SH INDEX  000001
  $ 108,432.50              │  3,134.26
  ▲ +1,420.2  (+1.33%)      │  ▼ -8.84  (-0.28%)
                            │
  24H High   109,210.00     │  Open     3,140.12
  24H Low    106,580.40     │  High     3,155.40
  Vol        18,342 BTC     │  Low      3,125.02
  Source     Binance        │  Turnover ¥3380亿
                            │  ● 开市中
```

## 架构

固件支持两种数据源，通过 `secrets.h` 中 `RLCD_DATA_MODE` 切换：

| 模式 | 值 | 适用场景 |
|------|-----|---------|
| **MQTT（国内推荐）** | `"mqtt"` | Cloudflare Worker Cron 推送 + VPS Broker，设备订阅 |
| **HTTP** | `"http"` | Cloudflare Worker / 本地 bridge，设备轮询 |

```
MQTT 模式（国内生产推荐）          HTTP 模式（开发/备选）
─────────────────────────          ─────────────────────
CF Worker Cron (每分钟)            bridge / CF Worker
  ↓ TCP publish                       ↓ GET /api/market
自建 Mosquitto (VPS)            ──►  ESP32-S3-RLCD-4.2
  topic: rlcd/market/report           HTTP 轮询 或 MQTT 订阅
                                      SHTC3 温湿度 + NTP 时间
```

HTTP 备选：Cloudflare Worker 或本地 Python bridge，方便 mock 调试和离线开发。

---

## 项目结构

```
market-monitor-RLCD/
├── cloudflare-worker/          # Cloudflare Workers serverless bridge
│   ├── src/worker.js           # Worker 主程序
│   ├── wrangler.toml           # Worker 配置
│   └── package.json
├── bridge/                    # Python 行情聚合服务（HTTP 模式）
│   ├── bridge.py              # FastAPI 主程序 + 后台刷新缓存
│   ├── schema.py              # Pydantic 数据模型
│   ├── sources/
│   │   ├── market.py          # BTC (Binance/OKX) + 上证指数 (东方财富/新浪)
│   │   └── weather.py         # open-meteo 天气 (无需 API key)
│   └── pyproject.toml
├── publisher/                 # 本地 MQTT publisher（开发/调试，生产用 CF Worker）
│   ├── publish.py             # 复用 bridge 数据源，推送到 Broker
│   └── pyproject.toml
├── firmware/                  # ESP-IDF v5 + LVGL v9 固件
│   ├── main/
│   │   ├── main.cpp           # 入口：WiFi、NTP、数据源任务
│   │   ├── secrets.h.example  # → 复制为 secrets.h 并填写配置
│   │   └── user_config.h      # 硬件引脚定义
│   ├── components/
│   │   ├── app_bsp/           # 屏幕 BSP 驱动
│   │   ├── net_app/           # WiFi STA + NTP (CST-8)
│   │   ├── sensor/            # SHTC3 温湿度
│   │   ├── ui_app/            # LVGL 行情 UI + 字体 + 图标
│   │   ├── market_parse/      # JSON → market_report_t（HTTP/MQTT 共用）
│   │   ├── usage_client/      # HTTP 传输层
│   │   ├── market_mqtt/       # MQTT 订阅传输层
│   │   └── user_app/          # 业务逻辑：按模式启动 HTTP 或 MQTT
│   ├── sdkconfig.defaults     # ESP32-S3 / PSRAM / Flash 配置
│   └── partitions.csv
└── README.md
```

---

## 一、MQTT 部署（国内生产推荐）

VPS 只跑 **Mosquitto Broker**；行情由 **Cloudflare Worker Cron** 拉取并 TCP 发布到 Broker（无需在 VPS 上跑 `publisher.py`）。

### 1.1 启动 Broker（VPS Docker bridge 模式）

```bash
# 见 ~/mosquitto/docker-compose.yml 或 tools/vps/mosquitto/docker-compose.yml
# ports: 1883:1883（mihomo 关 TUN 后 bridge 模式外网 MQTT 正常）
cd ~/mosquitto && docker compose up -d
```

建议配置 ACL：发布账号只能 publish，设备账号只能 subscribe `rlcd/market/report`。

### 1.2 部署 Cloudflare Worker（MQTT publisher）

```bash
cd cloudflare-worker
npm install
npx wrangler secret put MQTT_USER    # 发布账号
npx wrangler secret put MQTT_PASS
npm run deploy
```

`wrangler.toml` 已配置 Cron `* * * * *`（Cloudflare 最小 1 分钟）及 `MQTT_HOST` / `MQTT_TOPIC`。也可手动触发：

```bash
curl -X POST https://rlcd-market-monitor.<account>.workers.dev/api/publish \
  -H "X-RLCD-Token: $MARKET_AUTH_TOKEN"
```

验证：

```bash
mosquitto_sub -h your-vps -u rlcd-device -P '...' -t rlcd/market/report -C 1 | python3 -m json.tool
```

本地调试 publisher 见 `publisher/README.md`。

### 1.3 固件配置

`firmware/main/secrets.h`：

```c
#define RLCD_DATA_MODE  "mqtt"
#define RLCD_MQTT_URI   "mqtt://your-vps:1883"   // 生产用 mqtts://...:8883
#define RLCD_MQTT_USER  "rlcd-device"
#define RLCD_MQTT_PASS  "..."
#define RLCD_MQTT_TOPIC "rlcd/market/report"
```

编译烧录后，串口应出现 `market_mqtt: connected, subscribe rlcd/market/report`。

---

## 二、部署 Cloudflare Worker（HTTP 备选）

```bash
cd market-monitor-RLCD/cloudflare-worker
npm install
npm run deploy
```

部署后得到类似：

```text
https://rlcd-market-monitor.d0zingcat.workers.dev
```

验证：

```bash
curl 'https://rlcd-market-monitor.d0zingcat.workers.dev/api/market?mock=1'
curl 'https://rlcd-market-monitor.d0zingcat.workers.dev/api/market'
```

可选鉴权：

```bash
npx wrangler secret put MARKET_AUTH_TOKEN
```

固件中把 `RLCD_BRIDGE_URL` 配成 Worker URL：

```c
#define RLCD_BRIDGE_URL "https://rlcd-market-monitor.d0zingcat.workers.dev/api/market"
```

如果设置了 `MARKET_AUTH_TOKEN`，还要填：

```c
#define RLCD_BRIDGE_TOKEN "<same-token>"
```

## 三、本地 Python Bridge（HTTP 开发/mock）

### 前置条件

- Python 3.10+
- [uv](https://docs.astral.sh/uv/getting-started/installation/)（推荐）或 pip

```bash
# 安装 uv（如果还没有）
curl -LsSf https://astral.sh/uv/install.sh | sh
```

### 安装依赖

```bash
cd market-monitor-RLCD/bridge
uv sync
```

### 启动（局域网模式，供 ESP32 访问）

```bash
MARKET_HOST=0.0.0.0 uv run python bridge.py
```

仅本机测试时不需要 `MARKET_HOST=0.0.0.0`：

```bash
uv run python bridge.py
```

### 验证

```bash
# mock 数据（不请求外部 API）
curl 'http://localhost:7777/api/market?mock=1' | python3 -m json.tool

# 真实行情
curl 'http://localhost:7777/api/market' | python3 -m json.tool

# 健康检查
curl 'http://localhost:7777/healthz'
```

### 可选环境变量

| 变量 | 默认值 | 说明 |
|------|--------|------|
| `MARKET_HOST` | `127.0.0.1` | 监听地址，ESP32 访问时设为 `0.0.0.0` |
| `MARKET_PORT` | `7777` | 监听端口 |
| `MARKET_AUTH_TOKEN` | 空 | 鉴权 token，非空时 ESP32 需携带相同值 |
| `MARKET_REFRESH_SEC` | `30` | 后台刷新间隔（秒） |
| `MARKET_BTC_SOURCE` | `binance` | BTC 数据源：`binance` 或 `okx` |
| `MARKET_BTC_SYMBOL` | `BTCUSDT` | 交易对 |
| `MARKET_SH_INDEX_SECID` | `1.000001` | 上证指数 secid |
| `RLCD_WEATHER_LAT` | `31.2304` | 纬度（上海） |
| `RLCD_WEATHER_LON` | `121.4737` | 经度（上海） |
| `RLCD_WEATHER_CITY` | `SHANGHAI` | 屏幕显示的城市名（≤8字符） |

---

## 四、编译固件

### 2.1 安装 ESP-IDF（首次，约 2–3 GB）

```bash
mkdir -p ~/esp
git clone -b v5.4.1 --depth 1 https://github.com/espressif/esp-idf.git ~/esp/esp-idf
cd ~/esp/esp-idf
./install.sh esp32s3
```

> Windows 用户：从 [ESP-IDF 工具链安装页](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/get-started/windows-setup.html) 下载 Universal Online Installer。

### 2.2 修复 WiFi 库（shallow clone 需要此步骤，只做一次）

```bash
# 获取 ESP-IDF 期望的 WiFi 库 commit
WIFI_COMMIT=$(cd ~/esp/esp-idf && git ls-files -s components/esp_wifi/lib | awk '{print $2}')

# clone WiFi 库并 checkout 正确版本
rm -rf ~/esp/esp-idf/components/esp_wifi/lib
git clone https://github.com/espressif/esp32-wifi-lib.git ~/esp/esp-idf/components/esp_wifi/lib
cd ~/esp/esp-idf/components/esp_wifi/lib
git fetch --depth 50 origin "$WIFI_COMMIT"
git checkout "$WIFI_COMMIT"
```

### 2.3 配置 secrets.h

```bash
cd market-monitor-RLCD/firmware
cp main/secrets.h.example main/secrets.h
```

编辑 `main/secrets.h`，填入：

```c
#define RLCD_WIFI_SSID     "你的WiFi名称"      // 仅支持 2.4 GHz
#define RLCD_WIFI_PASSWORD "你的WiFi密码"

// 数据源："http" 或 "mqtt"
#define RLCD_DATA_MODE     "http"

// HTTP 模式
#define RLCD_BRIDGE_URL    "http://192.168.x.x:7777/api/market"
#define RLCD_BRIDGE_TOKEN  ""
#define RLCD_POLL_SEC      30

// MQTT 模式（见上文「一、MQTT 部署」）
#define RLCD_MQTT_URI      "mqtt://your-vps:1883"
#define RLCD_MQTT_USER     "rlcd-device"
#define RLCD_MQTT_PASS     ""
#define RLCD_MQTT_TOPIC    "rlcd/market/report"
```

查看本机局域网 IP（macOS）：

```bash
ipconfig getifaddr en0
```

### 2.4 编译

```bash
cd market-monitor-RLCD/firmware
source ~/esp/esp-idf/export.sh   # 激活 ESP-IDF 环境（每次新终端都要执行）
idf.py build
```

首次编译会自动下载 LVGL 9.x 组件（~50 MB），耗时约 5–10 分钟。  
编译成功后输出：

```
rlcd_dashboard.bin binary size 0x140910 bytes. Smallest app partition is 0x800000 bytes. 0x6bf6f0 bytes (84%) free.
```

---

## 五、烧录固件

### 连接设备

用 USB-C 线连接 ESP32-S3-RLCD-4.2 与电脑。macOS 自动识别串口：

```bash
ls /dev/cu.usbmodem*   # 例如 /dev/cu.usbmodem101
```

### 烧录

```bash
source ~/esp/esp-idf/export.sh
cd market-monitor-RLCD/firmware
idf.py -p /dev/cu.usbmodem101 flash
```

烧录成功标志：

```
Hash of data verified.   ← 出现 3 次
Leaving...
Hard resetting via RTS pin...
```

### 查看串口日志（可选）

```bash
idf.py -p /dev/cu.usbmodem101 monitor
# 退出：Ctrl + ]
```

日志输出示例：

```
I (1234) wifi: connected to YourSSID
I (2345) net_app: got IP 192.168.1.101
I (3456) usage_client: GET http://192.168.1.121:7777/api/market -> 200
I (3500) ui_app: BTC 108432.5  SH 3134.26
```

---

## 六、快捷脚本（macOS）

每次开发时，可以把以下内容保存为脚本直接复用：

### 编译 + 烧录一键脚本

```bash
#!/bin/zsh
source ~/esp/esp-idf/export.sh
cd /path/to/market-monitor-RLCD/firmware
idf.py build && idf.py -p /dev/cu.usbmodem101 flash
```

### 仅重新烧录（代码未变化时）

```bash
source ~/esp/esp-idf/export.sh
idf.py -p /dev/cu.usbmodem101 flash
```

---

## 七、完整工作流

```
1. 启动 bridge
   cd market-monitor-RLCD/bridge
   MARKET_HOST=0.0.0.0 uv run python bridge.py

2. （首次或修改固件后）编译
   source ~/esp/esp-idf/export.sh
   cd market-monitor-RLCD/firmware
   idf.py build

3. 烧录
   idf.py -p /dev/cu.usbmodem101 flash

4. 设备自动重启，连上 WiFi 后开始显示行情
```

---

## 八、调试技巧

### 先用 mock 模式验证 UI

修改 `firmware/main/secrets.h`：

```c
#define RLCD_BRIDGE_URL "http://192.168.x.x:7777/api/market?mock=1"
```

烧录后屏幕直接显示静态行情数据，不依赖外部网络，方便确认 UI 布局。验证无误后去掉 `?mock=1` 再次烧录。

### Bridge 日志

bridge 启动时终端会打印每次刷新结果：

```
BTC  binance BTCUSDT  108432.5  +1.33%
SH   eastmoney 000001  3134.26  -0.28%
Weather  open-meteo  8.2°C  Cloudy  SHANGHAI
```

### ESP32 串口日志

```bash
idf.py -p /dev/cu.usbmodem101 monitor
```

---

## 九、数据源说明

| 数据 | 主源 | Fallback | 鉴权 |
|------|------|----------|------|
| BTC/USDT | Binance public ticker | OKX public ticker | 无需 |
| 上证指数 | 东方财富 push2 API | 新浪财经行情 | 无需 |
| 天气 | open-meteo | — | 无需 |

行情数据仅用于显示，不构成投资建议。
