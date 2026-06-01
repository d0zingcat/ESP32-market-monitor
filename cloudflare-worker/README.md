# Cloudflare Worker

Serverless market bridge for the RLCD firmware.

Endpoints:

- `GET /healthz`
- `GET /api/market`
- `GET /api/market?mock=1`

Local development:

```bash
cd cloudflare-worker
npm install
npm run dev
```

Deploy:

```bash
npm run deploy
```

Optional token:

```bash
npx wrangler secret put MARKET_AUTH_TOKEN
```

After deployment, set firmware `RLCD_BRIDGE_URL` to:

```c
#define RLCD_BRIDGE_URL "https://rlcd-market-monitor.d0zingcat.workers.dev/api/market"
```

If `MARKET_AUTH_TOKEN` is set, put the same value in:

```c
#define RLCD_BRIDGE_TOKEN "<same-token>"
```
