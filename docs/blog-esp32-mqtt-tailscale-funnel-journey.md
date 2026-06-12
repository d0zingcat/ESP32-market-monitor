# ESP32 行情屏走自建 MQTT：从握手失败到 Tailscale Funnel 的排查实录

> 设备：Waveshare ESP32-S3-RLCD-4.2  
> Broker：VPS 自建 Eclipse Mosquitto  
> 目标：固件通过 **MQTTS** 订阅行情，并支持局域网唤醒 Mac  
> 记录日期：2026-06-11

---

## 背景

我们在做一块桌面行情屏：ESP32 订阅 MQTT topic 拿 BTC、上证、天气等数据，同时监听 `rlcd/wake/trigger` 在局域网里唤醒 Mac。

架构演进目标：

```
数据源 → Cloudflare Worker（Cron）→ MQTT Broker → ESP32 订阅 → 刷新屏幕
```

Broker 希望**自建 Mosquitto、原生 TLS、不经 Nginx 终结**，域名 `mqtt.example.com`。

---

## 现象：ESP32 就是连不上

串口反复出现：

```
E esp-tls-mbedtls: mbedtls_ssl_handshake returned -0x0050
I esp-tls-mbedtls: Certificate verified.
E esp-tls: Failed to open new connection
W market_mqtt: disconnected
```

- `-0x0050` = `MBEDTLS_ERR_NET_CONN_RESET`（TCP 被对端重置）
- 重连间隔约 10–30 秒
- Mosquitto 侧：`connection closed by client`，往往**收不到完整 TLS 握手**

对照组：

| 客户端 | 结果 |
|--------|------|
| ESP32 → 自建 Mosquitto | ❌ 失败 |
| ESP32 → EMQX 公网 Broker | ✅ TLS 1.3 正常 |
| Mac → `openssl s_client` 连 VPS | ✅ 正常 |

说明：**不是 ESP32 不会做 TLS**，问题出在「ESP32 ↔ 自建 Broker」这条链路上。

---

## 我们试过什么（以及为什么没用）

### 1. 证书 / TLS 配置方向

- Mosquitto 强制 TLS 1.3、调整 cipher / OpenSSL SECLEVEL
- 嵌入完整 Let's Encrypt 证书链（ISRG Root X1、YR1…）
- 换成自签名证书并 pin 进固件

**结果**：域名连接仍然 `-0x0050`。EMQX 能连，说明 mbedTLS 栈本身没问题。

### 2. 换端口

- `8883` → `443` → `18883`

**结果**：只要 ClientHello 里 SNI 还是 `mqtt.example.com`，ESP32 照样被 reset。  
**结论**：不是端口封锁，是 **SNI 域名** 触发了拦截。

### 3. WiFi 省电 / TLS 缓冲

排查期间曾：

- `esp_wifi_set_ps(WIFI_PS_NONE)` 关省电
- `MBEDTLS_SSL_OUT_CONTENT_LEN` 调到 8192

根因找到后已**还原**；当前连接稳定，说明这些不是主因。

### 4. 误以为要 WSS

后来确认：我们用的是 **mqtts**（MQTT over TLS），不是 **wss**（MQTT over WebSocket）。  
keepalive 解决长连接保活，**不能替代 TLS**；当前方案也不需要 WSS。

---

## 转折点：开 mbedTLS 调试日志

在 `sdkconfig` 启用 `CONFIG_MBEDTLS_DEBUG` 后，握手过程一目了然。

**失败（域名 + SNI）**：

```
client state: MBEDTLS_SSL_CLIENT_HELLO
ssl->f_send() returned 355          ← 含 SNI 的 ClientHello
client state: MBEDTLS_SSL_SERVER_HELLO
ssl->f_recv() returned -0x0050       ← 等 ServerHello 时被 RST
```

**成功（IP 直连、无 SNI）**：

```
ssl->f_send() returned 328          ← 更短，无 SNI
ssl->f_recv() returned 5            ← 收到 ServerHello
handshake: done
market_mqtt: connected
```

Mosquitto 日志也印证：ESP32 侧 TCP 建立了，但**带 SNI 的 ClientHello 经常到不了 Broker**。

---

## 根因：路由器 / ISP 对 SNI 的 DPI 注入 RST

| 观察 | 含义 |
|------|------|
| Mac 连 Broker 显示来源 IP `104.28.158.72` | 走了 Cloudflare/Surge 代理，绕开 DPI |
| ESP32 显示 ``<家庭公网IP>`` 直连 | 和 Mac 不是同一条路径 |
| Mac 上 `dig mqtt.example.com` → `198.18.x.x` | Surge fake-ip，本地测试易误判 |
| 公网 DNS → ``<VPS公网IP>`` | VPS 真实 IP |

**结论**：家庭网络对 TLS ClientHello 里的 **SNI `mqtt.example.com`** 做了 RST 注入（可能与未备案域名、家长控制、运营商 DPI 有关）。  
换端口无效，换证书无效，**换 SNI 域名才有效**。

> 日志里先出现 `Certificate verified` 再报错，容易误导——实际是握手未完成，该日志不能当作「已经连上」。

---

## 最终方案：Tailscale Funnel + 本地明文 Mosquitto

### 架构

```
ESP32 ── mqtts://your-node.your-tailnet.ts.net:443 ──► Tailscale Funnel（TLS 终结，LE 证书）
                                                      │
                                                      └── 明文 MQTT ──► 127.0.0.1:1883 Mosquitto
```

要点：

1. **Funnel 用 `--tls-terminated-tcp`**，不是把明文 1883 直接暴露公网（`--tcp` 明文不行，公网 Funnel 必须靠 TLS SNI 路由）。
2. **Mosquitto 只监听 `127.0.0.1:1883`**，不再自己挂证书。
3. **ESP32** 连 `*.ts.net`，用内置 `esp_crt_bundle` 校验 Let's Encrypt，**不用**自签名 CA。
4. **Cloudflare Worker** Cron 同样改为连 `your-node.your-tailnet.ts.net:443` 发行情。
5. **acme.sh 停掉**——Mosquitto 侧不再需要 LE 证书。

### VPS 配置

`tools/vps/mosquitto/config/mosquitto.conf`：

```conf
listener 1883
protocol mqtt
allow_anonymous false
password_file /mosquitto/config/passwd
```

`docker-compose.yml` 端口映射：

```yaml
ports:
  - "127.0.0.1:1883:1883"
```

启动 Funnel（需 sudo，重启 VPS 后需重新执行或做成 systemd）：

```bash
sudo tailscale funnel --bg --yes --tls-terminated-tcp=443 tcp://127.0.0.1:1883
```

VPS DNS 需正常（`systemd-resolved` 曾挂掉导致 Tailscale 无法向 LE 申请证书）：

```ini
# /etc/systemd/resolved.conf.d/dns.conf
[Resolve]
DNS=8.8.8.8 223.5.5.5
FallbackDNS=1.1.1.1
```

### 固件配置

`firmware/main/secrets.h`：

```c
#define RLCD_MQTT_URI       "mqtts://your-node.your-tailnet.ts.net:443"
#define RLCD_MQTT_CA_CERT   ""   // 空 → esp_crt_bundle
#define RLCD_WAKE_DEFAULT_TARGET  "192.168.1.100"
```

### Cloudflare Worker

`cloudflare-worker/wrangler.toml`：

```toml
MQTT_HOST = "your-node.your-tailnet.ts.net"
MQTT_PORT = "443"
MQTT_TLS = "1"
```

Cron 最小粒度 1 分钟，日志里 `cf-mq9xxxx` 客户端每分钟连一次发行情后断开。

### 验证结果

串口：

```
I market_mqtt: connected, subscribe rlcd/market/report
I market_parse: parsed btc=62820.30 sh=3987.01 weather=1
```

Mosquitto：

```
New client connected ... as ESP32_72FA60 (p4, c1, k120, u'iot')
```

协商：**TLS 1.3 / TLS_AES_256_GCM_SHA384**。

---

## 其他能力：Mac 唤醒

生产路径是 **ESP32 直接唤醒 Mac**，不是 Mac 上跑 `wake-agent`：

```
发布 rlcd/wake/trigger → ESP32 订阅 → lan_wake → 192.168.1.100
```

空 payload 时用固件默认目标 IP，实测串口：

```
I user_app: wake mqtt trigger len=0
I lan_wake: wake start target='192.168.1.100' ...
I lan_wake: target wake sent to 192.168.1.100
```

---

## 踩坑清单

| 坑 | 教训 |
|----|------|
| Mac 能连、ESP 不能 | 先对比**源 IP 和 DNS 解析路径**，别假设同一网络 |
| 换证书 / 换端口无效 | 多组件问题要在**每个边界采日志**，别过早下结论 |
| `Certificate verified` 仍失败 | 看完整握手状态机，别只看一行 INFO |
| Tailscale Funnel 报 TLS alert | VPS **systemd-resolved DNS 挂了**，LE 证书申请失败；修 DNS 后 `tailscale cert` 成功 |
| Funnel 要 `sudo` | `serve config denied` → `sudo tailscale funnel ...` |
| Mosquitto 日志全是 `cf-*` | Worker **每分钟短连接**刷屏；ESP32 **长连接**只有连/断才打日志 |
| 觉得更新慢 | Worker Cron **最小 1 分钟**；ESP 是被动订阅，不是轮询 |
| Mac 上 `wake_publish.py` 失败 | 本地 Surge fake-ip，应 VPS 本机 `mosquitto_pub` 或修 DNS |
| 排查 RST 时改的 WiFi/TLS 缓冲 | 根因解决后**已还原**，避免带着无效 workaround 上线 |

---

## 成果一览

| 组件 | 状态 |
|------|------|
| ESP32 ↔ MQTT | ✅ `mqtts://your-node.your-tailnet.ts.net:443`，Tailscale LE 证书 |
| Mosquitto | ✅ 本机 1883 明文，不暴露公网 TLS |
| Cloudflare Worker | ✅ 每分钟推送行情到同一 Broker |
| Mac 唤醒 | ✅ MQTT → ESP32 → LAN wake |
| acme.sh / Mosquitto 自签证书 | ✅ 已停用，简化运维 |

---

## 经验总结

1. **先证据，后改配置**：mbedTLS debug + Mosquitto 日志 + 对比实验（域名 vs IP、第三方 Broker vs 自建）比反复调 cipher 有效得多。
2. **SNI 是隐形杀手**：在部分国内家庭网络，自有域名 MQTTS 可能根本到不了服务器。
3. **Tailscale Funnel 适合 IoT 公网接入**：边缘 TLS 终结 + 内网明文 MQTT，ESP32 用标准 LE 校验即可。
4. **日志要会读**：`cf-*` 是发布者，`ESP32_*` 是订阅者；长连接客户端本来就很「安静」。
5. **keepalive ≠ 加密**：长连接要保活，但公网入口仍然要 TLS；不必为了保活去上 WSS。

---

## 后续可优化

- Funnel 做成 **systemd 服务**，VPS 重启自动恢复
- 若要 **30 秒行情**，Worker Cron 不够快，可改 VPS `publisher/` 定时任务
- 持久化 VPS **DNS 配置**，避免 Tailscale 证书续期再挂

---

## 相关文档

- [incident-esp32-mqtt-tls-2026-06-11.md](./incident-esp32-mqtt-tls-2026-06-11.md) — 故障前因后果简版
- [cloudflare-worker/README.md](../cloudflare-worker/README.md) — Worker Cron MQTT 发布
- [wake-agent/README.md](../wake-agent/README.md) — PC 侧唤醒调试工具（生产由 ESP32 代劳）

---

*如果你也在 ESP32 + 自建 Mosquitto 上遇到「证书校验过了却握手失败」，不妨先抓 ClientHello 有没有被 RST，再查 SNI 和网络路径——可能比调一整周 TLS 参数更接近真相。*
