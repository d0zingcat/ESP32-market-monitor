# Cloudflare Worker

Serverless 行情服务：HTTP `/api/market` 供固件轮询；**Cron + MQTT** 向 VPS Mosquitto 推送（生产推荐）。

## Endpoints

- `GET /healthz` — 健康检查（含 MQTT 配置是否齐全）
- `GET /api/market` — 完整行情 JSON（与 bridge schema 对齐）
- `GET /api/market?mock=1` — 模拟数据
- `POST /api/publish` — 手动触发一次 MQTT 行情发布（需 `X-RLCD-Token` 若已配置）
- `GET|POST /api/wake` — 向 `rlcd/wake/trigger` 发布唤醒命令（ESP32 / wake-agent 订阅）
  - `GET /api/wake` — 使用 `.env` 中的默认目标 IP
  - `GET /api/wake?target=192.168.1.100` — 指定目标
  - `GET /api/wake?wake_all=1` — 扫描子网唤醒 Apple 设备
  - `POST /api/wake` + JSON body：`{"target":"192.168.1.100"}` 或 `{"wake_all":true}`

## Cron MQTT publisher

`wrangler.toml` 中 `[triggers] crons = ["* * * * *"]`（Cloudflare 最小粒度 1 分钟）。

Broker 地址在**仓库根目录** `.env`（从 `.env.example` 复制，勿提交 git）：

- `MQTT_HOST` — Tailscale Funnel 域名
- `MQTT_PORT` — 默认 `443`
- `MQTT_TLS` — `1`
- `MQTT_TOPIC` — 默认 `rlcd/market/report`
- `WAKE_MQTT_TOPIC` — 默认 `rlcd/wake/trigger`
- `WAKE_DEFAULT_TARGET` / `RLCD_WAKE_DEFAULT_TARGET` — `/api/wake` 未指定 target 时的默认 IP

Secrets（`wrangler secret put`）：

- `MQTT_USER` — 发布账号
- `MQTT_PASS` — 发布密码
- `MARKET_AUTH_TOKEN` — 可选，保护 HTTP 与 `/api/publish`

## Local development

```bash
cd cloudflare-worker
npm install
npm run dev
```

测试 Cron（本地 wrangler dev）：

```bash
curl "http://localhost:8787/cdn-cgi/handler/scheduled?cron=*+*+*+*+*"
```

## Deploy

```bash
cp ../.env.example ../.env   # 填写 MQTT_HOST 等
npx wrangler secret put MQTT_USER
npx wrangler secret put MQTT_PASS
# optional:
npx wrangler secret put MARKET_AUTH_TOKEN
../tools/deploy_worker.sh    # 从 .env 注入 MQTT_HOST/PORT 后部署
```

## HTTP 模式固件

```c
#define RLCD_BRIDGE_URL "https://rlcd-market-monitor.d0zingcat.workers.dev/api/market"
#define RLCD_BRIDGE_TOKEN "<same-as-MARKET_AUTH_TOKEN-if-set>"
```
