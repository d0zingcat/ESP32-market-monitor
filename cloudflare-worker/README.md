# Cloudflare Worker

Serverless 行情服务：HTTP `/api/market` 供固件轮询；**Cron + MQTT** 向 VPS Mosquitto 推送（生产推荐）。

## Endpoints

- `GET /healthz` — 健康检查（含 MQTT 配置是否齐全）
- `GET /api/market` — 完整行情 JSON（与 bridge schema 对齐）
- `GET /api/market?mock=1` — 模拟数据
- `POST /api/publish` — 手动触发一次 MQTT 发布（需 `X-RLCD-Token` 若已配置）

## Cron MQTT publisher

`wrangler.toml` 中 `[triggers] crons = ["* * * * *"]`（Cloudflare 最小粒度 1 分钟）。

非敏感变量在 `wrangler.toml`：

- `MQTT_HOST` — Tailscale Funnel 域名（如 `your-node.your-tailnet.ts.net`）
- `MQTT_PORT` — 默认 `443`（Funnel TLS 终结）
- `MQTT_TLS` — `1` 启用 TLS（443 / 8883 自动启用）
- `MQTT_TOPIC` — 默认 `rlcd/market/report`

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
npx wrangler secret put MQTT_USER
npx wrangler secret put MQTT_PASS
# optional:
npx wrangler secret put MARKET_AUTH_TOKEN
npm run deploy
```

## HTTP 模式固件

```c
#define RLCD_BRIDGE_URL "https://rlcd-market-monitor.d0zingcat.workers.dev/api/market"
#define RLCD_BRIDGE_TOKEN "<same-as-MARKET_AUTH_TOKEN-if-set>"
```
