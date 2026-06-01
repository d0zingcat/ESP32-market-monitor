# bridge

FastAPI bridge for the RLCD market monitor.

```bash
uv sync
MARKET_HOST=0.0.0.0 uv run python bridge.py
curl 'http://localhost:7777/api/market?mock=1' | jq
curl 'http://localhost:7777/api/market' | jq
```

Endpoints:

- `GET /healthz`
- `GET /api/market`
- `GET /api/market?mock=1`

Environment:

- `MARKET_HOST`, default `127.0.0.1`
- `MARKET_PORT`, default `7777`
- `MARKET_AUTH_TOKEN`, optional, checked via `X-RLCD-Token`
- `MARKET_REFRESH_SEC`, default `30`
- `MARKET_BTC_SOURCE`, `binance` or `okx`
- `MARKET_BTC_SYMBOL`, default `BTCUSDT`
- `MARKET_SH_INDEX_SECID`, default `1.000001`
- `RLCD_WEATHER_LAT`, `RLCD_WEATHER_LON`, `RLCD_WEATHER_CITY`
