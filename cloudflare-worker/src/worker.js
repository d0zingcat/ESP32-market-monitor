const DEFAULTS = {
  BTC_SOURCE: "binance",
  BTC_SYMBOL: "BTCUSDT",
  SH_INDEX_SECID: "1.000001",
  WEATHER_LAT: "31.2304",
  WEATHER_LON: "121.4737",
  WEATHER_CITY: "SHANGHAI",
  CACHE_TTL_SEC: "30",
};

export default {
  async fetch(request, env, ctx) {
    const url = new URL(request.url);

    if (url.pathname === "/healthz") {
      return json({ ok: true, runtime: "cloudflare-workers" });
    }

    if (url.pathname !== "/api/market") {
      return json({ error: "not found" }, 404);
    }

    const token = env.MARKET_AUTH_TOKEN || "";
    if (token && request.headers.get("X-RLCD-Token") !== token) {
      return json({ error: "invalid or missing token" }, 401);
    }

    if (url.searchParams.get("mock") === "1") {
      return json(mockReport());
    }

    const ttl = Number(env.MARKET_CACHE_TTL_SEC || DEFAULTS.CACHE_TTL_SEC);
    const cacheKey = new Request(`${url.origin}/api/market:cache`);
    const cache = caches.default;
    const cached = await cache.match(cacheKey);
    if (cached) return cached;

    try {
      const report = await buildReport(env);
      const response = json(report, 200, {
        "Cache-Control": `public, max-age=${ttl}`,
      });
      ctx.waitUntil(cache.put(cacheKey, response.clone()));
      return response;
    } catch (error) {
      return json({ error: `${error.name || "Error"}: ${error.message || error}` }, 503);
    }
  },
};

async function buildReport(env) {
  const [btc, shanghai, weather] = await Promise.all([
    fetchBtc(env),
    fetchShanghai(env),
    fetchWeather(env),
  ]);
  return {
    updated_at: new Date().toISOString(),
    source: "cloudflare-worker",
    btc,
    shanghai,
    weather,
  };
}

function mockReport() {
  return {
    updated_at: new Date().toISOString(),
    source: "mock",
    btc: {
      symbol: "BTCUSDT",
      name: "Bitcoin",
      price: 108432.5,
      change: 1420.2,
      change_percent: 1.33,
      open: 107012.3,
      high: 109210.0,
      low: 106580.4,
      volume: 18342.0,
      turnover: 1985000000.0,
      currency: "USDT",
      source: "mock",
      market_open: true,
    },
    shanghai: {
      symbol: "000001",
      name: "SH INDEX",
      price: 3134.26,
      change: -8.84,
      change_percent: -0.28,
      open: 3140.12,
      high: 3155.4,
      low: 3125.02,
      volume: 242000000.0,
      turnover: 338000000000.0,
      currency: "CNY",
      source: "mock",
      market_open: true,
    },
    weather: {
      temp_c: 26.3,
      code: 2,
      condition: "Partly",
      icon: "partly",
      city: "SHANGHAI",
    },
  };
}

async function fetchBtc(env) {
  const source = (env.MARKET_BTC_SOURCE || DEFAULTS.BTC_SOURCE).toLowerCase();
  if (source === "okx") {
    try {
      return await fetchBtcOkx(env);
    } catch (_) {
      return await fetchBtcBinance(env);
    }
  }
  try {
    return await fetchBtcBinance(env);
  } catch (_) {
    return await fetchBtcOkx(env);
  }
}

async function fetchBtcBinance(env) {
  const symbol = (env.MARKET_BTC_SYMBOL || DEFAULTS.BTC_SYMBOL).toUpperCase();
  const url = `https://data-api.binance.vision/api/v3/ticker/24hr?symbol=${encodeURIComponent(symbol)}`;
  const d = await getJson(url);
  return {
    symbol,
    name: "Bitcoin",
    price: Number(d.lastPrice),
    change: Number(d.priceChange),
    change_percent: Number(d.priceChangePercent),
    open: Number(d.openPrice),
    high: Number(d.highPrice),
    low: Number(d.lowPrice),
    volume: Number(d.volume),
    turnover: Number(d.quoteVolume || 0),
    currency: "USDT",
    source: "binance",
    market_open: true,
  };
}

async function fetchBtcOkx(env) {
  const symbol = (env.MARKET_BTC_SYMBOL || DEFAULTS.BTC_SYMBOL).toUpperCase();
  const instId = symbol.replace("USDT", "-USDT");
  const url = `https://www.okx.com/api/v5/market/ticker?instId=${encodeURIComponent(instId)}`;
  const d = await getJson(url);
  const row = d.data[0];
  const last = Number(row.last);
  const open = Number(row.open24h);
  const change = last - open;
  return {
    symbol: instId,
    name: "Bitcoin",
    price: last,
    change,
    change_percent: open ? (change / open) * 100 : 0,
    open,
    high: Number(row.high24h),
    low: Number(row.low24h),
    volume: Number(row.vol24h),
    turnover: Number(row.volCcy24h || 0),
    currency: "USDT",
    source: "okx",
    market_open: true,
  };
}

async function fetchShanghai(env) {
  try {
    return await fetchShanghaiEastmoney(env);
  } catch (_) {
    return await fetchShanghaiSina();
  }
}

async function fetchShanghaiEastmoney(env) {
  const secid = env.MARKET_SH_INDEX_SECID || DEFAULTS.SH_INDEX_SECID;
  const fields = "f43,f44,f45,f46,f47,f48,f57,f58,f60,f169,f170";
  const url = `https://push2.eastmoney.com/api/qt/stock/get?secid=${encodeURIComponent(secid)}&fields=${fields}`;
  const d = await getJson(url);
  if (!d.data) throw new Error("eastmoney empty data");
  const row = d.data;
  const price = asNumber(row.f43, 100) || 0;
  const prevClose = asNumber(row.f60, 100);
  let change = asNumber(row.f169, 100);
  let pct = asNumber(row.f170, 100);
  if (change == null && prevClose != null) change = price - prevClose;
  if (pct == null && prevClose && change != null) pct = (change / prevClose) * 100;
  return {
    symbol: String(row.f57 || "000001"),
    name: "SH INDEX",
    price,
    change,
    change_percent: pct,
    open: asNumber(row.f46, 100),
    high: asNumber(row.f44, 100),
    low: asNumber(row.f45, 100),
    volume: asNumber(row.f47),
    turnover: asNumber(row.f48),
    currency: "CNY",
    source: "eastmoney",
    market_open: isCnMarketOpen(),
  };
}

async function fetchShanghaiSina() {
  const response = await fetch("https://hq.sinajs.cn/list=s_sh000001", {
    headers: {
      Referer: "https://finance.sina.com.cn",
      "User-Agent": "Mozilla/5.0 rlcd-market-monitor/0.1",
    },
  });
  if (!response.ok) throw new Error(`sina ${response.status}`);
  const buffer = await response.arrayBuffer();
  const text = decodeGbk(buffer);
  const payload = text.split('"')[1] || "";
  const parts = payload.split(",");
  const price = Number(parts[1] || 0);
  const change = Number(parts[2] || 0);
  const pct = Number(parts[3] || 0);
  const volume = Number(parts[4] || 0);
  const turnover = Number(parts[5] || 0) * 10000;
  return {
    symbol: "000001",
    name: "SH INDEX",
    price,
    change,
    change_percent: pct,
    open: null,
    high: null,
    low: null,
    volume,
    turnover,
    currency: "CNY",
    source: "sina",
    market_open: isCnMarketOpen(),
  };
}

async function fetchWeather(env) {
  const lat = env.RLCD_WEATHER_LAT || DEFAULTS.WEATHER_LAT;
  const lon = env.RLCD_WEATHER_LON || DEFAULTS.WEATHER_LON;
  const city = env.RLCD_WEATHER_CITY || DEFAULTS.WEATHER_CITY;
  const url =
    `https://api.open-meteo.com/v1/forecast?latitude=${encodeURIComponent(lat)}` +
    `&longitude=${encodeURIComponent(lon)}` +
    "&current=temperature_2m,weather_code,cloud_cover,precipitation&timezone=Asia/Shanghai";
  const d = await getJson(url);
  const cur = d.current || {};
  const code = Number(cur.weather_code || 0);
  const [condition, icon] = openMeteoCondition(code, Number(cur.cloud_cover || 0), Number(cur.precipitation || 0));
  return {
    temp_c: round(Number(cur.temperature_2m || 0), 1),
    code,
    condition,
    icon,
    city,
  };
}

async function getJson(url) {
  const response = await fetch(url, {
    headers: { "User-Agent": "Mozilla/5.0 rlcd-market-monitor/0.1" },
  });
  if (!response.ok) throw new Error(`${url} ${response.status}`);
  return await response.json();
}

function asNumber(value, scale = 1) {
  if (value == null || value === "-" || value === "") return null;
  const n = Number(value);
  return Number.isFinite(n) ? n / scale : null;
}

function isCnMarketOpen() {
  const parts = new Intl.DateTimeFormat("en-US", {
    timeZone: "Asia/Shanghai",
    weekday: "short",
    hour: "2-digit",
    minute: "2-digit",
    hour12: false,
  }).formatToParts(new Date());
  const get = (type) => parts.find((p) => p.type === type)?.value || "";
  const weekday = get("weekday");
  if (weekday === "Sat" || weekday === "Sun") return false;
  const minutes = Number(get("hour")) * 60 + Number(get("minute"));
  return (minutes >= 570 && minutes <= 690) || (minutes >= 780 && minutes <= 900);
}

function openMeteoCondition(code, cloudCover, precip) {
  if (code === 45 || code === 48) return ["Fog", "fog"];
  if ([71, 73, 75, 77, 85, 86].includes(code)) return ["Snow", "snow"];
  if (precip >= 2.0) return ["Heavy", "rain"];
  if (precip >= 0.3) return ["Rain", "rain"];
  if (precip > 0) return ["Drizzle", "rain"];
  if (cloudCover < 20) return ["Clear", "clear"];
  if (cloudCover < 50) return ["Partly", "partly"];
  if (cloudCover < 85) return ["Cloudy", "cloud"];
  return ["Overcast", "cloud"];
}

function decodeGbk(buffer) {
  try {
    return new TextDecoder("gbk").decode(buffer);
  } catch (_) {
    return new TextDecoder().decode(buffer);
  }
}

function round(value, digits) {
  const factor = 10 ** digits;
  return Math.round(value * factor) / factor;
}

function json(body, status = 200, headers = {}) {
  return new Response(JSON.stringify(body), {
    status,
    headers: {
      "Content-Type": "application/json; charset=utf-8",
      ...headers,
    },
  });
}
