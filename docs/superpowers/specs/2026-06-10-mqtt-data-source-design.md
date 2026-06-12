# MQTT 数据源设计规格

**日期：** 2026-06-10  
**分支：** `feat/mqtt-data-source`  
**状态：** 已批准

## 背景与目标

当前 ESP32 固件通过 HTTP 每 30 秒轮询 bridge 或 Cloudflare Worker 获取聚合行情 JSON。该方式依赖海外 Worker 或家里常开电脑，在国内网络环境下不稳定。

**目标：**

1. 固件可直接连接国内自建 MQTT Broker，订阅推送的行情数据。
2. 服务端只需运行轻量 publisher，将数据推送到 MQTT。
3. 保留现有 HTTP/bridge 路径，通过 `secrets.h` 配置自由切换部署方式。

**非目标：**

- 不删除 `bridge/` 或 `cloudflare-worker/`。
- 不在本阶段实现 per-device 个性化 topic 或多租户。
- 不在固件侧实现 MQTT publish（设备只订阅）。

## 现状架构

```
bridge.py / CF Worker          ESP32-S3
─────────────────────          ────────
聚合 Binance/东财/天气    ──HTTP GET──► usage_client.c
缓存 JSON /api/market              cJSON → market_report_t
                                   user_app → ui_app
```

关键文件：

| 层级 | 文件 | 职责 |
|------|------|------|
| Schema | `bridge/schema.py` | `MarketReport` Pydantic 模型 |
| 聚合 | `bridge/bridge.py`, `bridge/sources/*` | 拉取外部 API、HTTP 服务 |
| 传输 | `firmware/components/usage_client/` | HTTP GET + JSON 解析 |
| 业务 | `firmware/components/user_app/user_app.cpp` | 轮询任务、驱动 UI |
| 配置 | `firmware/main/secrets.h` | WiFi、bridge URL、轮询间隔 |

## 目标架构

```
VPS（国内）                         ESP32（家里）
──────────                         ─────────────
publisher.py                       mqtt_client 订阅
  │ 复用 bridge/sources               │ 收到消息 → market_parse
  │ 每 30s publish                    │ → ui_app 刷新
  ▼
自建 EMQX / Mosquitto
  topic: rlcd/market/report
  QoS 1, retain=true
```

## 方案选择

采用 **方案 A：HTTP + MQTT 双模式并存**。

- 生产环境：`RLCD_DATA_MODE=mqtt`，连国内 Broker。
- 开发/mock：`RLCD_DATA_MODE=http`，沿用 bridge `?mock=1`。
- 备选：`RLCD_DATA_MODE=http` + Cloudflare Worker URL。

## 数据契约

MQTT payload 与 `GET /api/market` 响应 JSON **完全一致**，沿用 `MarketReport` 结构：

```json
{
  "updated_at": "2026-06-10T08:00:00+00:00",
  "source": "mqtt-publisher",
  "btc": { "symbol": "BTCUSDT", "name": "Bitcoin", "price": 108432.5, "change": 1420.2, "change_percent": 1.33, "open": 107012.3, "high": 109210.0, "low": 106580.4, "volume": 18342.0, "turnover": 1985000000.0, "currency": "USDT", "source": "binance", "market_open": true },
  "eth": { "...": "..." },
  "shanghai": { "...": "..." },
  "csi2000": { "...": "..." },
  "sp500": { "...": "..." },
  "ndx": { "...": "..." },
  "weather": { "temp_c": 26.3, "code": 2, "condition": "Partly", "icon": "partly", "city": "SHANGHAI" }
}
```

固件解析后仍产出 `market_report_t`（定义于 `usage_client.h`，将迁移至 `market_parse.h`）。

## MQTT 协议约定

| 项 | 默认值 | 说明 |
|----|--------|------|
| Topic | `rlcd/market/report` | `RLCD_MQTT_TOPIC` 可覆盖 |
| QoS | 1 | 至少一次送达 |
| Retain | true | 设备上线立即获得最新行情 |
| 端口 | 8883 (TLS) / 1883 (调试) | 生产用 `mqtts://` |
| 认证 | username + password | Broker ACL 分离 publisher/device |
| 刷新间隔 | 30s | 与 `MARKET_REFRESH_SEC` 一致 |

### Broker ACL 建议（自建 EMQX/Mosquitto）

| 用户 | 权限 |
|------|------|
| `rlcd-publisher` | publish `rlcd/market/report` |
| `rlcd-device` | subscribe `rlcd/market/report` |

## 固件设计

### 新组件结构

```
firmware/components/
├── market_parse/     # JSON → market_report_t（从 usage_client 抽出）
├── usage_client/     # HTTP 传输（保留，调用 market_parse）
├── market_mqtt/      # MQTT 订阅传输（新建，避免与 ESP-IDF mqtt_client.h 同名冲突）
└── user_app/         # 按 RLCD_DATA_MODE 启动对应任务
```

### 配置（`secrets.h`）

```c
#define RLCD_DATA_MODE     "mqtt"   // "http" | "mqtt"

// HTTP 模式
#define RLCD_BRIDGE_URL    "https://..."
#define RLCD_BRIDGE_TOKEN  ""
#define RLCD_BRIDGE_HOST_HEADER ""
#define RLCD_POLL_SEC      30

// MQTT 模式
#define RLCD_MQTT_URI      "mqtts://your-vps.example.com:8883"
#define RLCD_MQTT_USER     "rlcd-device"
#define RLCD_MQTT_PASS     "..."
#define RLCD_MQTT_TOPIC    "rlcd/market/report"
#define RLCD_MQTT_CA_CERT  ""       // PEM，空=跳过校验（仅调试）
```

### `user_app` 行为

| 模式 | 任务 | 触发 UI 更新 |
|------|------|-------------|
| `http` | `usage_poll_task`（现有） | 每次 GET 成功 |
| `mqtt` | `mqtt_subscribe_task`（新建） | 每次 MQTT_DATA 事件 |

MQTT 断线：依赖 `esp_mqtt_client` 自动重连；重连后 retain 消息立即下发。

### 公共 API

```c
// market_parse.h
esp_err_t market_parse_json(const char *json, size_t len, market_report_t *out);

// usage_client.h（签名不变）
esp_err_t usage_client_fetch(const char *url, const char *token,
                             const char *host_header, market_report_t *out);

// market_mqtt.h
esp_err_t market_mqtt_start(const market_mqtt_cfg_t *cfg,
                            void (*on_report)(const market_report_t *, void *),
                            void *user_data);
void market_mqtt_stop(void);
```

## 服务端设计

### 新目录 `publisher/`

```
publisher/
├── publish.py        # 主循环：build report → MQTT publish
├── pyproject.toml    # paho-mqtt + 引用 bridge sources
└── README.md
```

`publish.py` 复用 `bridge.schema.MarketReport` 与 `bridge.sources.*` 的 fetch 函数，不启动 FastAPI。

### 环境变量

| 变量 | 默认值 | 说明 |
|------|--------|------|
| `MQTT_BROKER` | `mqtt://127.0.0.1:1883` | Broker URI |
| `MQTT_USER` | 空 | 用户名 |
| `MQTT_PASS` | 空 | 密码 |
| `MQTT_TOPIC` | `rlcd/market/report` | 发布 topic |
| `MQTT_QOS` | `1` | QoS |
| `MQTT_RETAIN` | `true` | retain 标志 |
| `MARKET_REFRESH_SEC` | `30` | 发布间隔 |

### 保留不变

- `bridge/` — 本地 HTTP 服务、mock、局域网
- `cloudflare-worker/` — 无 MQTT 时的 HTTP 备选

## 部署模式对照

| 场景 | `RLCD_DATA_MODE` | 服务端 |
|------|------------------|--------|
| 生产（国内，推荐） | `mqtt` | VPS publisher + 自建 EMQX |
| 本地 UI 调试 | `http` + `?mock=1` | `bridge.py` |
| 无 VPS、海外 | `http` | Cloudflare Worker |
| 局域网无公网 | `http` | `bridge.py` on LAN |

## 错误处理

| 场景 | 固件行为 |
|------|---------|
| MQTT 断线 | 自动重连；UI 保持上次数据并标记 stale |
| JSON 解析失败 | 丢弃消息，打日志，不更新 UI |
| HTTP 请求失败 | 现有行为：`ui_app_mark_stale()` |
| publisher 拉取 API 失败 | 跳过本次 publish，下次重试；可选发布带 `stale: true` 的缓存（YAGNI：首版不实现） |

## 测试策略

1. **单元级：** `market_parse` 用 bridge mock JSON 字符串验证解析。
2. **MQTT 本地：** Docker Mosquitto + `mosquitto_pub` 发 mock payload，串口确认解析日志。
3. **publisher：** 本地 Broker 上运行 `publish.py`，`mosquitto_sub` 验证 payload。
4. **回归：** `RLCD_DATA_MODE=http` + `?mock=1` 确认 UI 不变。
5. **端到端：** VPS Broker + publisher + 设备 MQTT 模式显示实时行情。

## 实施阶段

| 阶段 | 交付物 |
|------|--------|
| P1 | `market_parse` 组件，HTTP 路径回归 |
| P2 | `mqtt_client` 组件 + `user_app` 双模式 |
| P3 | `publisher/` 脚本 |
| P4 | README 与 Broker 部署文档 |

## 风险与缓解

| 风险 | 缓解 |
|------|------|
| ESP32 RAM 不足 | ESP32-S3 + PSRAM；mqtt buffer 限制 8KB |
| TLS 证书校验 | 生产配置 `RLCD_MQTT_CA_CERT`；调试可跳过 |
| Broker 单点 | retain 消息保证重连恢复；HTTP 模式作 fallback |
| JSON schema 漂移 | 共用 `bridge/schema.py` 作为唯一 schema 来源 |
