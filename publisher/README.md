# publisher

本地 MQTT publisher，复用 `bridge/sources` 拉行情并推送到 Broker。

**生产环境请使用 `cloudflare-worker/`**：Worker Cron 每分钟拉数据并通过 TCP 发布到 VPS Mosquitto，无需在服务器上常驻 Python 进程。

## Quick start（本地调试）

```bash
cd publisher
uv sync

# Terminal 1: local broker (Docker)
docker run --rm -p 1883:1883 eclipse-mosquitto:2

# Terminal 2: publish
MQTT_BROKER=mqtt://127.0.0.1:1883 uv run python publish.py

# Terminal 3: verify
mosquitto_sub -h 127.0.0.1 -t rlcd/market/report -C 1 | python3 -m json.tool
```

## Environment variables

| Variable | Default | Description |
|----------|---------|-------------|
| `MQTT_BROKER` | `mqtt://127.0.0.1:1883` | Broker URI (`mqtt://` or `mqtts://`) |
| `MQTT_USER` | empty | Username |
| `MQTT_PASS` | empty | Password |
| `MQTT_TOPIC` | `rlcd/market/report` | Publish topic |
| `MQTT_QOS` | `1` | QoS level |
| `MQTT_RETAIN` | `true` | Retain last message |
| `MARKET_REFRESH_SEC` | `30` | Publish interval (seconds) |

## Broker ACL (recommended)

| User | Permission |
|------|------------|
| publisher 账号 | publish `rlcd/market/report` |
| device 账号 | subscribe `rlcd/market/report` |

## Cloudflare Worker（生产）

见 `cloudflare-worker/README.md`：配置 `MQTT_USER` / `MQTT_PASS` secret，Cron 自动推送。

## Firmware config

Set in `firmware/main/secrets.h`:

```c
#define RLCD_DATA_MODE  "mqtt"
#define RLCD_MQTT_URI   "mqtt://your-vps:1883"
#define RLCD_MQTT_USER  "rlcd-device"
#define RLCD_MQTT_PASS  "..."
#define RLCD_MQTT_TOPIC "rlcd/market/report"
```
