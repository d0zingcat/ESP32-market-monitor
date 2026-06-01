# firmware

ESP-IDF v5.x firmware for Waveshare ESP32-S3-RLCD-4.2.

The app shows:

- BTC/USDT price, 24h change, high, low, volume
- Shanghai Composite index price, change, open, high, low, turnover
- NTP time
- SHTC3 indoor temperature/humidity
- Weather from the bridge payload

Build:

```bash
cp main/secrets.h.example main/secrets.h
$EDITOR main/secrets.h
idf.py set-target esp32s3
idf.py build flash monitor
```

Use the Cloudflare Worker URL first with mock data to verify display layout:

```c
#define RLCD_BRIDGE_URL "https://rlcd-market-monitor.<subdomain>.workers.dev/api/market?mock=1"
```

For local Python bridge development, use:

```c
#define RLCD_BRIDGE_URL "http://<bridge-ip>:7777/api/market?mock=1"
```
