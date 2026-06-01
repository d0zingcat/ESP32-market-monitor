# 把 ESP32-S3-RLCD-4.2 做成一个桌面行情屏

今天我们开始把 Waveshare ESP32-S3-RLCD-4.2 这块反射式 LCD 开发板改造成一个桌面行情监控屏。目标很明确：不用手机、不打开网页，只在桌面上一眼看到 BTC、上证指数、时间、日期、室内温湿度和天气。

这块板子本身很适合做这种低频信息看板。它有 4.2 英寸反射式屏幕，画面不是背光屏那种发亮的效果，更接近电子纸或纸面标签。行情、天气、时间这类信息不需要高刷新率，反而适合稳定地摆在桌面上。

## 目前的思路

我们没有让 ESP32 直接去请求所有金融接口，而是采用了一个更稳的两段式架构。最初版本使用本地 Python bridge，后来进一步改成 Cloudflare Worker 优先：

```text
公开行情 API / 天气 API
        ↓
Cloudflare Worker / Python bridge
        ↓  HTTPS / HTTP JSON
ESP32-S3-RLCD-4.2
        ↓
LVGL 单色仪表盘
```

这样做的好处是，板子上的固件可以保持简单，只需要定时请求一个统一 JSON 接口；真正容易变化的行情源、字段解析、fallback 策略都放在 Worker 或 Python bridge 里。以后如果 Binance、OKX、东方财富、新浪某个接口变了，只改服务端，不需要反复烧录 ESP32。

Cloudflare Worker 版本的优势是不用家里常开一台电脑。ESP32 可以直接访问 `https://rlcd-market-monitor.d0zingcat.workers.dev/api/market`。本地 Python bridge 仍然保留，适合开发、调试和离线验证。

## 数据源

BTC 行情目前优先使用 Binance 的公开 ticker 接口，OKX 作为备用源。我们只取公开市场数据，不涉及账户、不需要 API key，也不做交易。

上证指数这边，东方财富接口可以提供较完整的字段，例如开盘、最高、最低、成交额等。但测试时发现它偶尔会断开连接，所以我们加了新浪行情作为 fallback。新浪的 `s_sh000001` 能稳定返回上证指数的当前点位、涨跌、涨跌幅、成交量和成交额，足够用于屏幕展示。

天气暂时使用 open-meteo，不需要 key。室内温湿度直接使用板载 SHTC3 传感器读取。

## 固件界面

屏幕分成两栏：

左侧显示 BTC/USDT：

- 当前价格
- 24 小时涨跌
- 24 小时最高
- 24 小时最低
- 成交量
- 数据源

右侧显示上证指数：

- 当前点位
- 涨跌和涨跌幅
- 开盘
- 最高
- 最低
- 成交额
- 当前是否处于交易时段

顶部保留状态信息：时间、室内温湿度、室外天气和城市。

因为这块屏幕是单色反射式 LCD，我们没有依赖红绿颜色来表达涨跌，而是用 `+` / `-` 符号和数字本身表达方向。这样即使在 1-bit 显示上也清楚。

## 当前进展

我们已经完成了一个新的项目目录：

```text
market-monitor-RLCD/
```

里面包含三部分：

```text
cloudflare-worker/  Cloudflare Workers serverless 行情服务
bridge/             Python FastAPI 本地行情服务
firmware/           ESP-IDF + LVGL 固件
```

Worker 和本地 bridge 都可以返回统一 JSON：

```http
GET /api/market
GET /api/market?mock=1
```

mock 接口用于先验证屏幕 UI，不依赖真实网络行情。真实接口已经测试过 BTC 和上证指数解析，能正常返回数据。

固件部分已经从参考项目改造成行情仪表盘：原来的 Claude / DeepSeek 用量展示被替换成 BTC / 上证指数行情展示，HTTP 客户端也改成解析新的 market JSON。

## 安全和稳定性

Cloudflare Worker 可以配置 `MARKET_AUTH_TOKEN`，固件通过 `X-RLCD-Token` 请求头发送同一个 token。本地 Python bridge 默认只监听 `127.0.0.1`，避免一启动就把接口暴露到整个局域网。真正给 ESP32 使用本地 bridge 时，需要显式设置：

```bash
MARKET_HOST=0.0.0.0
```

如果不只监听本机，建议再设置一个 token：

```bash
MARKET_AUTH_TOKEN=<random-token>
```

固件会通过 `X-RLCD-Token` 请求头发送同一个 token。

行情接口也做了 fallback：BTC 默认 Binance，失败后用 OKX；上证指数默认东方财富，失败后用新浪。这样某个数据源短暂不可用时，屏幕仍然有机会继续更新。

## 下一步

下一步要做的是部署 Worker，然后重新配置并烧录固件。流程大概是：

```bash
cd market-monitor-RLCD/cloudflare-worker
npm install
npm run deploy
```

拿到 Workers URL 后，再配置固件：

```bash
cd market-monitor-RLCD/firmware
cp main/secrets.h.example main/secrets.h
```

然后在 `main/secrets.h` 里填入 Wi-Fi 和 bridge 地址：

```c
#define RLCD_WIFI_SSID     "your-ssid"
#define RLCD_WIFI_PASSWORD "your-pass"
#define RLCD_BRIDGE_URL    "https://rlcd-market-monitor.d0zingcat.workers.dev/api/market?mock=1"
#define RLCD_BRIDGE_TOKEN  ""
#define RLCD_POLL_SEC      30
```

建议先用 mock 模式烧录，确认 UI 在屏幕上显示正常；然后再把 URL 改成真实行情接口：

```c
#define RLCD_BRIDGE_URL    "https://rlcd-market-monitor.d0zingcat.workers.dev/api/market"
```

固件 HTTP client 已经补上 ESP-IDF 证书 bundle，可以访问 Cloudflare 的 HTTPS。等 ESP-IDF 环境准备好之后，就可以执行：

```bash
idf.py set-target esp32s3
idf.py build flash monitor
```

如果顺利，桌面上就会多一个不刺眼、低刷新、持续显示 BTC 和上证指数的小行情屏。

## 备注

这个项目只用于行情展示，不做交易，也不构成投资建议。行情数据来自公开接口，可能有延迟或临时不可用，适合作为桌面信息屏，而不是交易决策系统。
