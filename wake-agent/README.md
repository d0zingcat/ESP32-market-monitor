# wake-agent（可选，PC 侧调试工具）

> **生产推荐：由 ESP32 固件直接唤醒**（`firmware/components/lan_wake/`）。屏设备常驻局域网，订阅 `rlcd/wake/trigger` 后自行扫网并发送唤醒包，无需另开一台电脑。

本目录是 **PC 侧可选实现**，便于在没烧固件前本地调试唤醒逻辑。

局域网唤醒：订阅 MQTT 通知后扫描子网、识别 Apple/Mac 设备，并发送网络唤醒包。

适用于 Mac 开启 **「网络唤醒」**（系统设置 → 电池/节能 → 唤醒以供网络访问）后的远程唤醒场景。

## 架构（ESP32 生产路径）

```
MQTT publish (手机/自动化)              ESP32 行情屏（局域网常开）
        │                                        │
        ▼                                        ▼
  rlcd/wake/trigger  ──subscribe──►  TCP SYN 扫子网 + ARP 识别 Apple
  payload 可为空或 JSON                      魔术包 / 多端口探测
```

## 架构（本目录 PC 调试路径）

```
MQTT publish  ──►  wake-agent（Python，需 LAN 内另有一台常开电脑）
```

## Quick start

```bash
cd wake-agent
uv sync

# 单次本地测试（不连 MQTT）
uv run python wake_agent.py --once

# 指定 IP 唤醒
uv run python wake_agent.py --once 192.168.1.42

# 常驻：订阅 MQTT
MQTT_BROKER=mqtt://your-vps:1883 \
MQTT_USER=wake-agent \
MQTT_PASS=... \
uv run python wake_agent.py
```

触发唤醒（另一终端）：

```bash
# 空 payload 即可
mosquitto_pub -h your-vps -u publisher -P '...' -t rlcd/wake/trigger -m ''

# 或指定目标 IP
mosquitto_pub -h your-vps -u publisher -P '...' \
  -t rlcd/wake/trigger \
  -m '{"target":"192.168.1.42"}'
```

也可用 `tools/wake_publish.py`（见下文）。

## MQTT payload（可选）

| 字段 | 说明 |
|------|------|
| `target` / `ip` | 只唤醒该 IP，跳过全子网扫描 |
| `subnet` | CIDR，如 `192.168.1.0/24`（默认自动检测本机 /24） |
| `wake_all` | `true` 时对所有在线主机发唤醒包，不限 Apple |

## 环境变量

| 变量 | 默认值 | 说明 |
|------|--------|------|
| `MQTT_BROKER` | `mqtt://127.0.0.1:1883` | Broker URI |
| `MQTT_USER` / `MQTT_PASS` | 空 | 认证 |
| `WAKE_MQTT_TOPIC` | `rlcd/wake/trigger` | 订阅 topic |
| `WAKE_SUBNET` | 空（自动） | 扫描子网 CIDR |
| `WAKE_ALL` | `false` | 是否唤醒所有主机 |
| `WAKE_SCAN_WORKERS` | `64` | ping 并发数 |
| `WAKE_PING_TIMEOUT_SEC` | `0.35` | 单次 ping 超时（秒） |

## Broker ACL 建议

| 账号 | 权限 |
|------|------|
| publisher / 自动化 | publish `rlcd/wake/trigger` |
| wake-agent | subscribe `rlcd/wake/trigger` |

## Mac 端前置条件

1. **系统设置 → 电池（或节能）→ 唤醒以供网络访问**：开启
2. Mac 与 wake-agent 在同一子网
3. 路由器未隔离客户端（AP isolation）

唤醒方式：对目标 IP 发送魔术包（若有 MAC）、TCP 探测（9/22/80/445/548/5900/7000）及 ICMP ping。

## 测试发布脚本

```bash
cd wake-agent
MQTT_BROKER=mqtt://127.0.0.1:1883 uv run python ../tools/wake_publish.py
```
