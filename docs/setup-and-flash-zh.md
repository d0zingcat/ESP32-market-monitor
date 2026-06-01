# 部署和烧录记录

这篇记录 `market-monitor-RLCD` 从 Cloudflare Worker / 本地 bridge 启动到 ESP32-S3-RLCD-4.2 烧录的完整操作步骤。目标是以后换机器、重刷固件或排查问题时，可以直接照着执行。

## 1. 准备目录

项目目录：

```bash
cd /Users/d0zingcat/Workspace/valley/hardware/waveshare-esp32-s3-rlcd-4.2/market-monitor-RLCD
```

主要分两部分：

```text
bridge/     Python FastAPI 行情服务
cloudflare-worker/ Cloudflare Workers serverless 行情服务
firmware/   ESP-IDF 固件
```

## 2. 部署 Cloudflare Worker（推荐）

Worker 负责从公开行情接口抓数据，并在公网 HTTPS 上提供统一 JSON：

```http
GET /api/market
GET /api/market?mock=1
```

进入 Worker 目录：

```bash
cd cloudflare-worker
```

安装依赖：

```bash
npm install
```

本地开发：

```bash
npm run dev
```

部署：

```bash
npm run deploy
```

部署完成后会得到一个 Workers URL，例如：

```text
https://rlcd-market-monitor.d0zingcat.workers.dev
```

验证 mock 数据：

```bash
curl 'https://rlcd-market-monitor.d0zingcat.workers.dev/api/market?mock=1'
```

验证真实行情：

```bash
curl 'https://rlcd-market-monitor.d0zingcat.workers.dev/api/market'
```

### 可选：启用 token

```bash
npx wrangler secret put MARKET_AUTH_TOKEN
```

输入 token 后，Worker 会要求请求带：

```http
X-RLCD-Token: <same-token>
```

固件里对应：

```c
#define RLCD_BRIDGE_TOKEN  "<same-token>"
```

## 3. 启动本地 Python bridge（备用）

bridge 负责从公开行情接口抓数据，并在本机提供一个统一 JSON：

```http
GET /api/market
GET /api/market?mock=1
```

进入 bridge 目录：

```bash
cd bridge
```

安装依赖：

```bash
UV_CACHE_DIR=.uv-cache uv sync
```

先只在本机启动：

```bash
UV_CACHE_DIR=.uv-cache uv run python bridge.py
```

验证 mock 数据：

```bash
curl 'http://127.0.0.1:7777/api/market?mock=1' | jq
```

验证真实行情：

```bash
curl 'http://127.0.0.1:7777/api/market' | jq
```

如果能看到 `btc`、`shanghai`、`weather` 三个字段，bridge 基本正常。

## 4. 让 ESP32 能访问本地 bridge

ESP32 不在电脑本机上，所以 bridge 需要监听局域网地址。

启动时设置：

```bash
MARKET_HOST=0.0.0.0 UV_CACHE_DIR=.uv-cache uv run python bridge.py
```

然后查 Mac 的局域网 IP，例如：

```bash
ipconfig getifaddr en0
```

假设返回：

```text
192.168.1.42
```

那么 ESP32 应访问：

```text
http://192.168.1.42:7777/api/market
```

建议先用 mock：

```text
http://192.168.1.42:7777/api/market?mock=1
```

## 5. 本地 bridge 可选：启用 token

如果 bridge 监听 `0.0.0.0`，建议设置 token：

```bash
MARKET_HOST=0.0.0.0 \
MARKET_AUTH_TOKEN=<random-token> \
UV_CACHE_DIR=.uv-cache uv run python bridge.py
```

固件里需要填同一个 token：

```c
#define RLCD_BRIDGE_TOKEN  "<random-token>"
```

如果只是在家里临时测试，可以先留空。

## 6. 配置固件

进入固件目录：

```bash
cd ../firmware
```

复制配置文件：

```bash
cp main/secrets.h.example main/secrets.h
```

编辑：

```bash
$EDITOR main/secrets.h
```

如果使用 Cloudflare Worker，最小配置示例：

```c
#pragma once

#define RLCD_WIFI_SSID     "your-ssid"
#define RLCD_WIFI_PASSWORD "your-pass"

#define RLCD_BRIDGE_URL    "https://rlcd-market-monitor.d0zingcat.workers.dev/api/market?mock=1"
#define RLCD_BRIDGE_TOKEN  ""

#define RLCD_POLL_SEC      30
```

如果使用本地 Python bridge，配置示例：

```c
#pragma once

#define RLCD_WIFI_SSID     "your-ssid"
#define RLCD_WIFI_PASSWORD "your-pass"

#define RLCD_BRIDGE_URL    "http://192.168.1.42:7777/api/market?mock=1"
#define RLCD_BRIDGE_TOKEN  ""

#define RLCD_POLL_SEC      30
```

注意：

- Wi-Fi 必须是 2.4 GHz，ESP32 不支持 5 GHz。
- 第一次建议保留 `?mock=1`，先确认屏幕 UI。
- mock 正常后，再改成真实接口：

```c
#define RLCD_BRIDGE_URL    "http://192.168.1.42:7777/api/market"
```

## 7. 编译和烧录

需要 ESP-IDF v5.x。

确认工具存在：

```bash
idf.py --version
```

设置目标芯片：

```bash
idf.py set-target esp32s3
```

编译：

```bash
idf.py build
```

连接开发板后，确认串口：

```bash
ls /dev/cu.*
```

之前这块板识别到的串口是：

```text
/dev/cu.usbmodem101
```

烧录并打开串口监视器：

```bash
idf.py -p /dev/cu.usbmodem101 flash monitor
```

退出串口监视器：

```text
Ctrl+]
```

如果自动烧录失败，可以按住板子的 `BOOT` 键再执行烧录，或在烧录开始连接时短按 `RST`。

## 8. 验证顺序

使用 Cloudflare Worker 时，建议按这个顺序验证：

1. Worker mock：

   ```bash
   curl 'https://rlcd-market-monitor.d0zingcat.workers.dev/api/market?mock=1'
   ```

2. Worker 真实行情：

   ```bash
   curl 'https://rlcd-market-monitor.d0zingcat.workers.dev/api/market'
   ```

3. 固件使用 Worker mock URL 烧录，确认屏幕显示 BTC / SH INDEX。

4. 固件改成 Worker 真实 URL 后重新烧录。

使用本地 bridge 时，建议按这个顺序验证：

1. bridge 本机 mock：

   ```bash
   curl 'http://127.0.0.1:7777/api/market?mock=1' | jq
   ```

2. bridge 局域网 mock：

   ```bash
   curl 'http://192.168.1.42:7777/api/market?mock=1' | jq
   ```

3. 固件使用 mock URL 烧录，确认屏幕显示 BTC / SH INDEX。

4. bridge 真实行情：

   ```bash
   curl 'http://192.168.1.42:7777/api/market' | jq
   ```

5. 固件改成真实 URL 后重新烧录。

## 9. 常见问题

### ESP32 访问 Cloudflare Worker 失败

检查：

- `RLCD_BRIDGE_URL` 是否是 `https://rlcd-market-monitor.d0zingcat.workers.dev/api/market`。
- 如果 Worker 设置了 `MARKET_AUTH_TOKEN`，固件 `RLCD_BRIDGE_TOKEN` 是否一致。
- 固件是否包含 HTTPS 证书 bundle。当前工程已在 `usage_client.c` 中挂载 `esp_crt_bundle_attach`。
- 设备时间是否已经通过 NTP 同步。TLS 校验证书依赖时间，刚开机时如果 NTP 还没同步，第一次请求可能失败，后续轮询会恢复。

### ESP32 连不上 bridge

检查：

- bridge 是否用 `MARKET_HOST=0.0.0.0` 启动。
- `RLCD_BRIDGE_URL` 是否用了电脑的局域网 IP，而不是 `127.0.0.1`。
- Mac 防火墙是否阻止了 7777 端口。
- ESP32 和电脑是否在同一个 Wi-Fi / LAN。

### 屏幕一直显示 waiting 或 bridge offline

先用电脑请求同一个 URL：

```bash
curl 'http://192.168.1.42:7777/api/market?mock=1'
```

如果电脑也访问不到，问题在 bridge 或网络；如果电脑能访问，问题多半在 Wi-Fi、token 或固件 URL。

### 上证指数没有 high / low / open

这是 fallback 到新浪接口时的正常情况。新浪简版接口返回当前价、涨跌、涨跌幅、成交量和成交额，但不一定有开盘、最高、最低。东方财富接口可用时字段会更完整。

### 真实行情接口偶尔失败

bridge 已经做了 fallback：

- BTC：Binance 失败后尝试 OKX。
- 上证指数：东方财富失败后尝试新浪。

如果 `/api/market` 返回 503，可以先看 bridge 终端日志，再单独测试网络。

## 10. 当前状态

截至目前：

- 已新增 Cloudflare Worker serverless bridge。
- bridge 已经能返回 mock 数据。
- bridge 已经验证过真实 BTC 和上证指数数据。
- 固件代码已经改成行情 UI 和 market JSON 解析。
- 固件 HTTP client 已补 HTTPS 证书 bundle，可访问 Workers URL。

下一步是部署 Worker，把 `RLCD_BRIDGE_URL` 改成 Workers URL 后重新烧录。
