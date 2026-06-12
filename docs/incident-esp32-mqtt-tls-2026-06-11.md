# ESP32 自建 Mosquitto MQTTS 连接失败 — 前因后果

记录日期：2026-06-11

## 现象

ESP32 连接自建 Mosquitto（`mqtts://mqtt.example.com:8883`）时持续失败：

```
E esp-tls-mbedtls: mbedtls_ssl_handshake returned -0x0050
I esp-tls-mbedtls: Certificate verified.
E esp-tls: Failed to open new connection
W market_mqtt: disconnected
```

- `-0x0050` = `MBEDTLS_ERR_NET_CONN_RESET`（TCP 连接被重置）
- 重连间隔约 10–30 秒，Mosquitto 日志显示 `connection closed by client`
- 同一网络下，Mac 用 `openssl s_client` 可正常完成 TLS 1.3 握手
- ESP32 连接 EMQX 公网 Broker 时 TLS 1.3 正常

## 排查过程（按时间线）

### 1. 初期误判：证书 / TLS 版本 / Broker 配置

曾尝试但均未解决：

| 尝试 | 结果 |
|------|------|
| Mosquitto 强制 TLS 1.3 | 仍失败 |
| 调整 OpenSSL cipher / SECLEVEL | 仍失败 |
| 嵌入完整 Let's Encrypt 证书链 | 仍失败 |
| 换用自签名证书 | 仍失败（域名连接时） |
| Mosquitto 从 8883 改到 443 | 仍失败（域名连接时） |

这些方向都未能解释「EMQX 能连、Mac 能连、仅 ESP32 + 自建 Broker 失败」的组合。

### 2. 启用 mbedTLS 调试日志 — 关键转折

在 `sdkconfig` 开启 `CONFIG_MBEDTLS_DEBUG`，串口可见完整握手流程：

**失败场景（域名 `mqtt.example.com`）：**

```
client state: MBEDTLS_SSL_CLIENT_HELLO
ssl->f_send() returned 355          ← ClientHello 已发出（含 SNI）
client state: MBEDTLS_SSL_SERVER_HELLO
ssl->f_recv() returned -80 (-0x0050) ← 等待 ServerHello 时连接被 RST
```

**成功场景（IP ``<VPS公网IP>``）：**

```
ssl->f_send() returned 328          ← ClientHello 更短（无 SNI）
ssl->f_recv() returned 5            ← 收到 ServerHello
received ServerHello message
...
handshake: done
market_mqtt: connected
```

差异：带 SNI 的 ClientHello 为 355 字节，不带 SNI 为 328 字节（少 27 字节 SNI 扩展）。

### 3. Mosquitto 服务端日志对比

| 客户端 | 来源 IP | Mosquitto 看到的行为 |
|--------|---------|---------------------|
| Mac（域名） | 104.28.158.72（Cloudflare 代理） | TLS 成功 |
| Mac（直连 IP） | `<家庭公网IP>` | TLS 成功 |
| ESP32（域名） | `<家庭公网IP>` | TCP 建立后立即断开，**未收到 ClientHello** |
| ESP32（IP 直连） | `<家庭公网IP>` | TLS 1.3 成功，MQTT CONNECT 正常 |

说明：ESP32 内核认为已 `send()` ClientHello，但带 SNI 的包在到达 VPS 前被中间设备丢弃并注入 RST。

### 4. DNS 辅助发现

Mac 上 `dig mqtt.example.com` 返回 `198.18.9.121`（Surge/Clash fake-ip），
公网 DNS（8.8.8.8）返回 ``<VPS公网IP>``（VPS 真实 IP）。

这解释了为何 Mac 测试与 ESP32 行为不一致：Mac 流量走本地代理，ESP32 直连公网。

## 根因

**家庭路由器或 ISP 的 DPI（深度包检测）对 TLS ClientHello 中的 SNI 字段 `mqtt.example.com` 进行了 RST 注入。**

不是以下问题：

- ❌ Mosquitto TLS 配置错误（Mac 直连 VPS IP 可验证 Broker 正常）
- ❌ ESP32 mbedTLS 不支持 TLS 1.3（EMQX 已验证）
- ❌ Let's Encrypt 证书链问题（换自签名仍失败）
- ❌ 8883 端口被封锁（改 443 后域名连接仍失败）
- ❌ WiFi 功耗模式（已设 `WIFI_PS_NONE`）

## 修复方案

绕过 SNI：ESP32 用 VPS IP 直连，配合自签名证书 pin。

| 配置项 | 值 |
|--------|-----|
| URI | `mqtts://`<VPS公网IP>`:443` |
| CA 证书 | 自签名 PEM 嵌入 `secrets.h` 的 `RLCD_MQTT_CA_CERT` |
| 主机名校验 | `skip_cert_common_name_check = true`（`market_mqtt.c`） |
| Mosquitto 端口 | 443（额外规避 8883 可能的拦截） |
| Mosquitto 证书 | `selftest.pem` / `selftest.key`（自签名，CN=mqtt.example.com） |
| 协商结果 | TLS 1.3 / `TLS_AES_256_GCM_SHA384` |

修复后串口日志：

```
I user_app: MQTT mode uri=mqtts://`<VPS公网IP>`:443 ...
I market_mqtt: connected, subscribe rlcd/market/report
I market_mqtt: subscribe wake rlcd/wake/trigger
I market_parse: parsed btc=62907.30 sh=3987.01 weather=1
```

Mosquitto 日志：

```
New client connected from `<家庭公网IP>`:61479 as ESP32_72FA60 (p4, c1, k120, u'iot').
Client ESP32_72FA60 negotiated TLSv1.3 cipher TLS_AES_256_GCM_SHA384
```

## 涉及文件

```
firmware/main/secrets.h                          # URI 改为 IP，嵌入自签名 CA
firmware/components/market_mqtt/market_mqtt.c    # skip_cert_common_name_check
tools/vps/mosquitto/config/mosquitto.conf        # listener 443 + selftest 证书
tools/vps/mosquitto/docker-compose.yml           # 端口映射 443:443
```

## 后续注意事项

1. **自签名证书有效期**：当前测试证书约 30 天（至 2026-07-11），到期需重新生成并烧录固件。
2. **IP 变更**：VPS IP 变化时需同步更新 `secrets.h` 并重新烧录。
3. **长期方案**（任选）：
   - 生成 10 年有效期自签名证书，减少维护频率
   - 在路由器上关闭 DPI / 家长控制 / 安全检测
   - 换用不被 SNI 拦截的域名
4. **Mac 开发机**：本地 Surge/Clash fake-ip 会影响 DNS 测试，排查网络问题时应用公网 DNS（`dig @8.8.8.8`）或直连 IP 验证。

## 经验总结

多组件网络问题（ESP32 ↔ 路由器/ISP ↔ VPS）应先在**每个边界采集证据**，再下结论：

1. 客户端详细日志（mbedTLS debug）→ 定位失败发生在握手哪一步
2. 服务端日志（Mosquitto）→ 确认数据是否到达 Broker
3. 对比实验（域名 vs IP、代理 vs 直连、第三方 Broker vs 自建）→ 缩小变量
4. 避免在证据不足时反复调 TLS 版本 / 证书链 / cipher（本次浪费了多轮）
