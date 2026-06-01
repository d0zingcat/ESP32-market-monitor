# Session Summary - 2026-06-01

本记录用于后续继续开发 `market-monitor-RLCD` 时快速恢复上下文。

## 项目目录

```text
/Users/d0zingcat/Workspace/valley/hardware/waveshare-esp32-s3-rlcd-4.2
```

相关目录：

```text
ESP32-S3-RLCD-4.2/     Waveshare 官方示例包
market-monitor-RLCD/   当前行情屏项目
```

## 项目目标

把 Waveshare ESP32-S3-RLCD-4.2 做成桌面行情屏，显示：

- BTC/USDT
- 上证指数
- 时间
- 室内温湿度
- 室外天气

数据服务从本地 Python bridge 扩展为 Cloudflare Worker 优先，固件直接访问 Worker HTTPS endpoint。

## 硬件状态

已确认开发板连接 Mac 后可识别：

```text
串口：/dev/cu.usbmodem101
芯片：ESP32-S3
PSRAM：8MB
Flash：16MB
```

已经用项目内 `.venv` 安装 `esptool`，并成功烧录官方 factory 固件：

```text
ESP32-S3-RLCD-4.2/03_Firmware/01_Factory_V1.bin
烧录地址：0x0
结果：Hash of data verified
```

## 参考项目审计

参考项目：

```text
https://github.com/CEJXXX/token-monitor-RLCD
```

审计重点：

- bridge 默认暴露风险
- systemd 配置与 README 的局域网部署冲突
- HTTPS 文档和固件证书配置不一致
- Wi-Fi 无限阻塞
- `ccusage@latest` 运行时依赖不稳定

基于该项目结构创建了行情版 `market-monitor-RLCD`。

## 当前项目结构

```text
market-monitor-RLCD/
├── cloudflare-worker/   Cloudflare Workers serverless 行情服务
├── bridge/              Python FastAPI 本地行情服务，作为备用
├── firmware/            ESP-IDF + LVGL 固件
├── docs/                项目记录和部署文档
└── README.md
```

## Cloudflare Worker

Worker 已部署成功：

```text
https://rlcd-market-monitor.d0zingcat.workers.dev
```

线上接口：

```text
GET /healthz
GET /api/market
GET /api/market?mock=1
```

已验证：

```bash
curl 'https://rlcd-market-monitor.d0zingcat.workers.dev/healthz'
curl 'https://rlcd-market-monitor.d0zingcat.workers.dev/api/market?mock=1'
curl 'https://rlcd-market-monitor.d0zingcat.workers.dev/api/market'
```

真实行情返回过：

- BTC：Binance
- 上证指数：Eastmoney
- 天气：open-meteo

Worker 源码：

```text
market-monitor-RLCD/cloudflare-worker/src/worker.js
```

Wrangler dry-run 和部署均通过。

## 数据源策略

BTC：

- 默认 Binance public ticker
- 失败 fallback 到 OKX public ticker

上证指数：

- 默认东方财富 `push2.eastmoney.com`
- 失败 fallback 到新浪 `hq.sinajs.cn/list=s_sh000001`

天气：

- open-meteo

所有数据仅用于显示，不做交易，不构成投资建议。

## 固件状态

固件已改成行情 UI：

- 左栏 BTC/USDT
- 右栏上证指数
- 顶部时间、室内温湿度、天气

固件 HTTP client 已支持 HTTPS：

```text
firmware/components/usage_client/usage_client.c
```

关键点：

- 已引入 `esp_crt_bundle.h`
- `esp_http_client_config_t` 使用 `esp_crt_bundle_attach`
- `sdkconfig.defaults` 启用证书 bundle

固件配置样例已改为 Worker URL：

```c
#define RLCD_BRIDGE_URL "https://rlcd-market-monitor.d0zingcat.workers.dev/api/market"
```

mock 测试 URL：

```c
#define RLCD_BRIDGE_URL "https://rlcd-market-monitor.d0zingcat.workers.dev/api/market?mock=1"
```

## 文档

已新增/更新：

```text
docs/build-log-zh.md
docs/setup-and-flash-zh.md
README.md
cloudflare-worker/README.md
firmware/README.md
```

## Codex 配置

已修改：

```text
~/.codex/config.toml
```

当前配置：

```toml
approvals_reviewer = "auto_review"
approval_policy = "on-request"
sandbox_mode = "workspace-write"
```

备份：

```text
~/.codex/config.toml.bak-auto-review
```

## 下一步

1. 更新实际固件配置：

   ```text
   market-monitor-RLCD/firmware/main/secrets.h
   ```

   设置 Wi-Fi 和：

   ```c
   #define RLCD_BRIDGE_URL "https://rlcd-market-monitor.d0zingcat.workers.dev/api/market?mock=1"
   ```

2. 先用 mock URL 编译烧录，确认 UI：

   ```bash
   cd market-monitor-RLCD/firmware
   idf.py set-target esp32s3
   idf.py build
   idf.py -p /dev/cu.usbmodem101 flash monitor
   ```

3. mock 正常后，切换真实 URL：

   ```c
   #define RLCD_BRIDGE_URL "https://rlcd-market-monitor.d0zingcat.workers.dev/api/market"
   ```

4. 重新烧录并观察真实行情。

如果第一次 HTTPS 请求失败，可能是设备刚启动时 NTP 时间未同步；等待下一轮轮询即可。
