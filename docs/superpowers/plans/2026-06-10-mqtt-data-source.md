# MQTT 数据源 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 为 RLCD 固件增加 MQTT 订阅数据源，同时保留 HTTP/bridge 模式，通过 `secrets.h` 切换部署方式。

**Architecture:** 将 JSON 解析抽成 `market_parse` 共享模块；`usage_client` 保留 HTTP 传输；新增 `market_mqtt` 组件（避免与 ESP-IDF `mqtt_client.h` 同名）用 `esp_mqtt_client` 订阅 retain 消息；服务端新增 `publisher/` 脚本复用 bridge 数据拉取逻辑推送到自建 Broker。

**Tech Stack:** ESP-IDF v5.4 + esp_mqtt_client + cJSON；Python 3.10 + paho-mqtt + bridge/sources；EMQX/Mosquitto 自建 Broker

**Spec:** `docs/superpowers/specs/2026-06-10-mqtt-data-source-design.md`

**Branch:** `feat/mqtt-data-source`

---

## 文件结构预览

| 操作 | 路径 | 职责 |
|------|------|------|
| Create | `firmware/components/market_parse/market_parse.h` | `market_report_t` 类型 + 解析 API |
| Create | `firmware/components/market_parse/market_parse.c` | cJSON 解析实现 |
| Create | `firmware/components/market_parse/CMakeLists.txt` | 组件注册 |
| Modify | `firmware/components/usage_client/usage_client.h` | 移除类型定义，include market_parse.h |
| Modify | `firmware/components/usage_client/usage_client.c` | 删除解析函数，调用 market_parse |
| Modify | `firmware/components/usage_client/CMakeLists.txt` | 添加 market_parse 依赖 |
| Create | `firmware/components/market_mqtt/market_mqtt.h` | MQTT 配置 + 启动 API |
| Create | `firmware/components/market_mqtt/market_mqtt.c` | esp_mqtt_client 封装 |
| Create | `firmware/components/market_mqtt/CMakeLists.txt` | 组件注册 |
| Modify | `firmware/components/user_app/user_app.h` | 新 TaskInit 签名 |
| Modify | `firmware/components/user_app/user_app.cpp` | 双模式任务分发 |
| Modify | `firmware/components/user_app/CMakeLists.txt` | 添加 market_mqtt 依赖 |
| Modify | `firmware/main/main.cpp` | 读取 RLCD_DATA_MODE |
| Modify | `firmware/main/secrets.h.example` | 添加 MQTT 配置项 |
| Create | `publisher/publish.py` | MQTT 发布主程序 |
| Create | `publisher/pyproject.toml` | 依赖 |
| Create | `publisher/README.md` | 部署说明 |
| Modify | `README.md` | 添加 MQTT 部署章节 |

---

### Task 1: 抽取 market_parse 组件

**Files:**
- Create: `firmware/components/market_parse/market_parse.h`
- Create: `firmware/components/market_parse/market_parse.c`
- Create: `firmware/components/market_parse/CMakeLists.txt`
- Modify: `firmware/components/usage_client/usage_client.h`
- Modify: `firmware/components/usage_client/usage_client.c`
- Modify: `firmware/components/usage_client/CMakeLists.txt`

- [ ] **Step 1: 创建 market_parse.h**

将 `usage_client.h` 中的类型定义和解析 API 声明移至新文件：

```c
// firmware/components/market_parse/market_parse.h
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
#include <stddef.h>
#include "esp_err.h"

typedef struct {
    char   symbol[16];
    char   name[24];
    double price;
    double change;
    double change_percent;
    double open;
    double high;
    double low;
    double volume;
    double turnover;
    char   currency[8];
    char   source[16];
    bool   market_open;
    bool   valid;
} market_quote_t;

typedef struct {
    double  temp_c;
    int32_t code;
    char    condition[16];
    char    icon[10];
    char    city[16];
    bool    valid;
} market_weather_t;

typedef struct {
    char             updated_at[32];
    market_quote_t   btc;
    market_quote_t   eth;
    market_quote_t   shanghai;
    market_quote_t   csi2000;
    market_quote_t   sp500;
    market_quote_t   ndx;
    market_weather_t weather;
    bool             stale;
} market_report_t;

esp_err_t market_parse_json(const char *json, size_t len, market_report_t *out);

#ifdef __cplusplus
}
#endif
```

- [ ] **Step 2: 创建 market_parse.c**

从 `usage_client.c` 剪切 `num`、`boolean`、`str_field`、`parse_quote` 及 `usage_client_fetch` 中的 cJSON 解析部分，组成：

```c
// firmware/components/market_parse/market_parse.c
#include "market_parse.h"
#include <string.h>
#include "cJSON.h"
#include "esp_log.h"

static const char *TAG = "market_parse";

// ... 粘贴 parse_quote 等静态辅助函数 ...

esp_err_t market_parse_json(const char *json, size_t len, market_report_t *out)
{
    memset(out, 0, sizeof(*out));
    cJSON *root = cJSON_ParseWithLength(json, len);
    if (!root) return ESP_ERR_INVALID_RESPONSE;

    str_field(root, "updated_at", out->updated_at, sizeof(out->updated_at));
    out->stale = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "stale"));
    parse_quote(cJSON_GetObjectItemCaseSensitive(root, "btc"),      &out->btc);
    parse_quote(cJSON_GetObjectItemCaseSensitive(root, "eth"),      &out->eth);
    parse_quote(cJSON_GetObjectItemCaseSensitive(root, "shanghai"), &out->shanghai);
    parse_quote(cJSON_GetObjectItemCaseSensitive(root, "csi2000"),  &out->csi2000);
    parse_quote(cJSON_GetObjectItemCaseSensitive(root, "sp500"),    &out->sp500);
    parse_quote(cJSON_GetObjectItemCaseSensitive(root, "ndx"),      &out->ndx);

    const cJSON *w = cJSON_GetObjectItemCaseSensitive(root, "weather");
    if (cJSON_IsObject(w)) {
        out->weather.temp_c = num(w, "temp_c");
        str_field(w, "condition", out->weather.condition, sizeof(out->weather.condition));
        str_field(w, "icon", out->weather.icon, sizeof(out->weather.icon));
        str_field(w, "city", out->weather.city, sizeof(out->weather.city));
        out->weather.valid = cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(w, "temp_c"));
    }

    cJSON_Delete(root);
    ESP_LOGI(TAG, "parsed btc=%.2f sh=%.2f weather=%d",
             out->btc.price, out->shanghai.price, out->weather.valid);
    return (out->btc.valid && out->shanghai.valid) ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
}
```

- [ ] **Step 3: 创建 CMakeLists.txt**

```cmake
idf_component_register(
    SRCS "market_parse.c"
    INCLUDE_DIRS "./"
    PRIV_REQUIRES json
)
```

- [ ] **Step 4: 精简 usage_client**

`usage_client.h` 改为：

```c
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
#include "market_parse.h"
#include "esp_err.h"

esp_err_t usage_client_fetch(const char *url, const char *token,
                             const char *host_header, market_report_t *out);

#ifdef __cplusplus
}
#endif
```

`usage_client_fetch` 末尾将 `cJSON_Parse` + 解析块替换为：

```c
    return market_parse_json(buf, (size_t)body_len, out);
```

`usage_client/CMakeLists.txt` 添加 `market_parse` 到 `PRIV_REQUIRES`。

- [ ] **Step 5: 编译验证 HTTP 模式回归**

```bash
source ~/esp/esp-idf/export.sh
cd firmware
idf.py build
```

Expected: 编译成功，无链接错误。

- [ ] **Step 6: Commit**

```bash
git add firmware/components/market_parse/ firmware/components/usage_client/
git commit -m "refactor: extract market_parse from usage_client"
```

---

### Task 2: 新增 market_mqtt 组件

**Files:**
- Create: `firmware/components/market_mqtt/market_mqtt.h`
- Create: `firmware/components/market_mqtt/market_mqtt.c`
- Create: `firmware/components/market_mqtt/CMakeLists.txt`

> 组件命名为 `market_mqtt` 而非 `mqtt_client`，避免与 ESP-IDF 内置 `mqtt_client.h` 头文件冲突。

- [ ] **Step 1: 创建 market_mqtt.h**

```c
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
#include "esp_err.h"
#include "market_parse.h"

typedef struct {
    const char *uri;
    const char *username;
    const char *password;
    const char *topic;
    const char *ca_cert_pem;
} market_mqtt_cfg_t;

typedef void (*market_mqtt_report_cb_t)(const market_report_t *report, void *user_data);

esp_err_t market_mqtt_start(const market_mqtt_cfg_t *cfg,
                            market_mqtt_report_cb_t on_report,
                            void *user_data);
void market_mqtt_stop(void);

#ifdef __cplusplus
}
#endif
```

- [ ] **Step 2: 创建 market_mqtt.c**

```c
#include "market_mqtt.h"
#include <stdlib.h>
#include <string.h>
#include "mqtt_client.h"
#include "esp_log.h"

static const char *TAG = "market_mqtt";
static esp_mqtt_client_handle_t s_client = NULL;
static market_mqtt_report_cb_t s_cb = NULL;
static void *s_user_data = NULL;

static void mqtt_event_handler(void *handler_args, esp_event_base_t base,
                               int32_t event_id, void *event_data)
{
    esp_mqtt_event_handle_t event = (esp_mqtt_event_handle_t)event_data;
    switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED:
        ESP_LOGI(TAG, "connected, subscribe %s", (const char *)handler_args);
        esp_mqtt_client_subscribe(s_client, (const char *)handler_args, 1);
        break;
    case MQTT_EVENT_DATA: {
        market_report_t rep;
        if (market_parse_json(event->data, (size_t)event->data_len, &rep) == ESP_OK && s_cb) {
            s_cb(&rep, s_user_data);
        } else {
            ESP_LOGW(TAG, "parse failed, len=%d", event->data_len);
        }
        break;
    }
    case MQTT_EVENT_DISCONNECTED:
        ESP_LOGW(TAG, "disconnected");
        break;
    default:
        break;
    }
}

esp_err_t market_mqtt_start(const market_mqtt_cfg_t *cfg,
                            market_mqtt_report_cb_t on_report,
                            void *user_data)
{
    if (!cfg || !cfg->uri || !cfg->topic) return ESP_ERR_INVALID_ARG;
    s_cb = on_report;
    s_user_data = user_data;

    esp_mqtt_client_config_t mqtt_cfg = {
        .broker.address.uri = cfg->uri,
        .credentials.username = cfg->username,
        .credentials.authentication.password = cfg->password,
        .buffer.size = 8192,
    };
    if (cfg->ca_cert_pem && cfg->ca_cert_pem[0]) {
        mqtt_cfg.broker.verification.certificate = cfg->ca_cert_pem;
    }

    s_client = esp_mqtt_client_init(&mqtt_cfg);
    if (!s_client) return ESP_ERR_NO_MEM;

    char *topic_copy = strdup(cfg->topic);
    esp_mqtt_client_register_event(s_client, ESP_EVENT_ANY_ID, mqtt_event_handler, topic_copy);
    return esp_mqtt_client_start(s_client);
}

void market_mqtt_stop(void)
{
    if (s_client) {
        esp_mqtt_client_stop(s_client);
        esp_mqtt_client_destroy(s_client);
        s_client = NULL;
    }
}
```

- [ ] **Step 3: 创建 CMakeLists.txt**

```cmake
idf_component_register(
    SRCS "market_mqtt.c"
    INCLUDE_DIRS "./"
    PRIV_REQUIRES mqtt market_parse
)
```

- [ ] **Step 4: 编译验证**

```bash
cd firmware && idf.py build
```

Expected: 编译成功。

- [ ] **Step 5: Commit**

```bash
git add firmware/components/market_mqtt/
git commit -m "feat: add market_mqtt component for market report subscription"
```

---

### Task 3: user_app 双模式 + secrets 配置

**Files:**
- Modify: `firmware/components/user_app/user_app.h`
- Modify: `firmware/components/user_app/user_app.cpp`
- Modify: `firmware/components/user_app/CMakeLists.txt`
- Modify: `firmware/main/main.cpp`
- Modify: `firmware/main/secrets.h.example`

- [ ] **Step 1: 更新 secrets.h.example**

```c
// 数据源： "http" 或 "mqtt"
#define RLCD_DATA_MODE     "http"

// ── HTTP 模式 ──
#define RLCD_BRIDGE_URL    "https://rlcd-market-monitor.d0zingcat.workers.dev/api/market"
#define RLCD_BRIDGE_HOST_HEADER ""
#define RLCD_BRIDGE_TOKEN  ""
#define RLCD_POLL_SEC      30

// ── MQTT 模式 ──
#define RLCD_MQTT_URI      "mqtt://192.168.1.100:1883"
#define RLCD_MQTT_USER     "rlcd-device"
#define RLCD_MQTT_PASS     ""
#define RLCD_MQTT_TOPIC    "rlcd/market/report"
#define RLCD_MQTT_CA_CERT  ""
```

- [ ] **Step 2: 更新 user_app.h**

```c
typedef struct {
    const char *data_mode;       // "http" | "mqtt"
    const char *bridge_url;
    const char *token;
    const char *host_header;
    int         poll_sec;
    const char *mqtt_uri;
    const char *mqtt_user;
    const char *mqtt_pass;
    const char *mqtt_topic;
    const char *mqtt_ca_cert;
} user_app_cfg_t;

void UserApp_TaskInit(const user_app_cfg_t *cfg);
```

- [ ] **Step 3: 更新 user_app.cpp**

添加 MQTT 回调和模式分发：

```cpp
#include "market_mqtt.h"

static void on_mqtt_report(const market_report_t *rep, void *user_data)
{
    (void)user_data;
    if (Lvgl_lock(-1)) {
        s_last_report = *rep;
        s_have_report = true;
        ui_app_set_page(s_page, &s_last_report);
        Lvgl_unlock();
    }
}

void UserApp_TaskInit(const user_app_cfg_t *cfg)
{
    xTaskCreatePinnedToCore(clock_task, "clock", 4 * 1024, NULL, 3, NULL, 1);

    if (cfg && cfg->data_mode && strcmp(cfg->data_mode, "mqtt") == 0) {
        market_mqtt_cfg_t mc = {
            .uri = cfg->mqtt_uri,
            .username = cfg->mqtt_user,
            .password = cfg->mqtt_pass,
            .topic = cfg->mqtt_topic,
            .ca_cert_pem = cfg->mqtt_ca_cert,
        };
        ESP_LOGI(TAG, "starting MQTT mode uri=%s topic=%s", mc.uri, mc.topic);
        ESP_ERROR_CHECK(market_mqtt_start(&mc, on_mqtt_report, NULL));
        return;
    }

    // 默认 HTTP 模式（现有 poll_cfg_t + usage_poll_task 逻辑）
    poll_cfg_t *pcfg = (poll_cfg_t *)calloc(1, sizeof(*pcfg));
    strncpy(pcfg->url, cfg->bridge_url, sizeof(pcfg->url) - 1);
    if (cfg->token) strncpy(pcfg->token, cfg->token, sizeof(pcfg->token) - 1);
    if (cfg->host_header) strncpy(pcfg->host_header, cfg->host_header, sizeof(pcfg->host_header) - 1);
    pcfg->poll_sec = cfg->poll_sec > 0 ? cfg->poll_sec : 30;
    xTaskCreatePinnedToCore(usage_poll_task, "usage_poll", 6 * 1024, pcfg, 4, NULL, 1);
}
```

- [ ] **Step 4: 更新 main.cpp**

```cpp
#ifndef RLCD_DATA_MODE
#define RLCD_DATA_MODE "http"
#endif
#ifndef RLCD_MQTT_URI
#define RLCD_MQTT_URI ""
#endif
// ... 其他 MQTT 宏默认值 ...

    user_app_cfg_t cfg = {
        .data_mode      = RLCD_DATA_MODE,
        .bridge_url     = RLCD_BRIDGE_URL,
        .token          = RLCD_BRIDGE_TOKEN,
        .host_header    = RLCD_BRIDGE_HOST_HEADER,
        .poll_sec       = RLCD_POLL_SEC,
        .mqtt_uri       = RLCD_MQTT_URI,
        .mqtt_user      = RLCD_MQTT_USER,
        .mqtt_pass      = RLCD_MQTT_PASS,
        .mqtt_topic     = RLCD_MQTT_TOPIC,
        .mqtt_ca_cert   = RLCD_MQTT_CA_CERT,
    };
    UserApp_TaskInit(&cfg);
```

- [ ] **Step 5: 更新 user_app/CMakeLists.txt**

```cmake
PRIV_REQUIRES net_app usage_client market_mqtt ui_app app_bsp sensor
```

- [ ] **Step 6: 本地 MQTT 冒烟测试**

终端 1 — 启动 Mosquitto（Docker）：

```bash
docker run --rm -p 1883:1883 eclipse-mosquitto:2
```

终端 2 — 发布 mock JSON（从 bridge 获取）：

```bash
curl -s 'http://localhost:7777/api/market?mock=1' | \
  mosquitto_pub -h 127.0.0.1 -t rlcd/market/report -l -r
```

固件 `secrets.h` 设 `RLCD_DATA_MODE "mqtt"`，`RLCD_MQTT_URI "mqtt://<电脑IP>:1883"`，烧录后串口应出现：

```
I market_mqtt: connected, subscribe rlcd/market/report
I market_parse: parsed btc=108432.50 sh=3134.26 weather=1
```

- [ ] **Step 7: HTTP 模式回归**

`secrets.h` 改回 `RLCD_DATA_MODE "http"` + `?mock=1`，确认屏幕正常。

- [ ] **Step 8: Commit**

```bash
git add firmware/components/user_app/ firmware/main/
git commit -m "feat: support http and mqtt data modes via secrets.h"
```

---

### Task 4: publisher 服务端脚本

**Files:**
- Create: `publisher/publish.py`
- Create: `publisher/pyproject.toml`
- Create: `publisher/README.md`

- [ ] **Step 1: 创建 pyproject.toml**

```toml
[project]
name = "rlcd-publisher"
version = "0.1.0"
requires-python = ">=3.10"
dependencies = [
    "paho-mqtt>=2.0",
    "pydantic>=2.6",
]

[tool.uv]
package = false
```

publisher 通过 `sys.path` 引用上级 `bridge/` 模块（与 monorepo 布局一致）。

- [ ] **Step 2: 创建 publish.py**

```python
#!/usr/bin/env python3
from __future__ import annotations

import json
import os
import sys
import time
from datetime import datetime, timezone
from pathlib import Path

import paho.mqtt.client as mqtt

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "bridge"))

from schema import MarketReport
from sources.market import fetch_btc, fetch_eth, fetch_shanghai, fetch_csi2000, fetch_sp500, fetch_ndx
from sources.weather import fetch_weather

BROKER = os.environ.get("MQTT_BROKER", "mqtt://127.0.0.1:1883")
USER = os.environ.get("MQTT_USER") or None
PASS = os.environ.get("MQTT_PASS") or None
TOPIC = os.environ.get("MQTT_TOPIC", "rlcd/market/report")
QOS = int(os.environ.get("MQTT_QOS", "1"))
RETAIN = os.environ.get("MQTT_RETAIN", "true").lower() in ("1", "true", "yes")
INTERVAL = int(os.environ.get("MARKET_REFRESH_SEC", "30"))


def build_report() -> MarketReport:
    return MarketReport(
        updated_at=datetime.now(timezone.utc),
        source="mqtt-publisher",
        btc=fetch_btc(),
        eth=fetch_eth(),
        shanghai=fetch_shanghai(),
        csi2000=fetch_csi2000(),
        sp500=fetch_sp500(),
        ndx=fetch_ndx(),
        weather=fetch_weather(),
    )


def main() -> None:
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
    if USER:
        client.username_pw_set(USER, PASS)
    client.connect(BROKER.replace("mqtt://", "").replace("mqtts://", "").split(":")[0],
                   int(BROKER.rsplit(":", 1)[-1]) if ":" in BROKER.split("//")[-1] else 1883)
    client.loop_start()
    print(f"publishing to {TOPIC} every {INTERVAL}s via {BROKER}", flush=True)

    while True:
        try:
            payload = build_report().model_dump(mode="json")
            client.publish(TOPIC, json.dumps(payload), qos=QOS, retain=RETAIN)
            print(f"published btc={payload['btc']['price']} sh={payload['shanghai']['price']}", flush=True)
        except Exception as exc:
            print(f"publish error: {exc}", flush=True)
        time.sleep(INTERVAL)


if __name__ == "__main__":
    main()
```

> 注：Broker URI 解析可改用 `urllib.parse` 更健壮，实现时按 paho-mqtt 文档处理 `mqtt://` / `mqtts://`。

- [ ] **Step 3: 本地验证 publisher**

```bash
cd publisher
uv sync
# 终端 1: docker mosquitto
# 终端 2:
MQTT_BROKER=mqtt://127.0.0.1:1883 uv run python publish.py
# 终端 3:
mosquitto_sub -h 127.0.0.1 -t rlcd/market/report -C 1 | python3 -m json.tool
```

Expected: 输出完整 MarketReport JSON，`btc.price` 为实时值。

- [ ] **Step 4: 创建 publisher/README.md**

记录环境变量、EMQX Docker 部署示例、ACL 配置、与固件 `secrets.h` 的对应关系。

- [ ] **Step 5: Commit**

```bash
git add publisher/
git commit -m "feat: add MQTT publisher reusing bridge data sources"
```

---

### Task 5: 文档更新

**Files:**
- Modify: `README.md`
- Modify: `firmware/main/secrets.h.example`（若 Task 3 未完整更新）

- [ ] **Step 1: README 新增「MQTT 部署（推荐·国内）」章节**

内容包含：
- 架构图（publisher → Broker → ESP32）
- Broker 部署（EMQX Docker 一行命令）
- publisher 启动命令
- 固件 `RLCD_DATA_MODE=mqtt` 配置示例
- 与 HTTP/bridge/Worker 模式的对照表

- [ ] **Step 2: Commit**

```bash
git add README.md
git commit -m "docs: add MQTT deployment guide"
```

---

## Spec 覆盖自检

| Spec 要求 | 对应 Task |
|-----------|----------|
| market_parse 共享模块 | Task 1 |
| usage_client 保留 HTTP | Task 1 |
| market_mqtt 订阅 | Task 2 |
| user_app 双模式 | Task 3 |
| secrets.h 配置 | Task 3 |
| publisher/ 脚本 | Task 4 |
| bridge/CF Worker 保留 | 无改动（符合 spec） |
| retain + QoS 1 | Task 2 + Task 4 |
| README 文档 | Task 5 |
| 错误处理 stale | Task 3（MQTT 断线日志 + 保留上次数据） |

## 执行选项

Plan 已保存至 `docs/superpowers/plans/2026-06-10-mqtt-data-source.md`。

**两种执行方式：**

1. **Subagent-Driven（推荐）** — 每个 Task 派发独立 subagent，任务间做 review，迭代快
2. **Inline Execution** — 在本会话中按 Task 顺序直接实现，每完成一个 Task 做 checkpoint

你想用哪种方式开始实现？
