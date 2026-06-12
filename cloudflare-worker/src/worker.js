import { mqttPublish } from "./mqtt.js";

const DEFAULTS = {
  BTC_SOURCE: "binance",
  BTC_SYMBOL: "BTCUSDT",
  SH_INDEX_SECID: "1.000001",
  WEATHER_LAT: "31.2304",
  WEATHER_LON: "121.4737",
  WEATHER_CITY: "SHANGHAI",
  CACHE_TTL_SEC: "30",
  MQTT_TOPIC: "rlcd/market/report",
  WAKE_MQTT_TOPIC: "rlcd/wake/trigger",
  MQTT_PORT: "443",
};

const PLACEHOLDER_QUOTES = {
  eth: quote("ETHUSDT", "Ethereum", 0, "USDT", "unavailable"),
  csi2000: quote("932000", "CSI 2000", 0, "CNY", "unavailable"),
  sp500: quote("^GSPC", "S&P 500", 0, "USD", "unavailable"),
  ndx: quote("^NDX", "NDX 100", 0, "USD", "unavailable"),
};

export default {
  async fetch(request, env, ctx) {
    const url = new URL(request.url);

    if (url.pathname === "/healthz") {
      return json({
        ok: true,
        runtime: "cloudflare-workers",
        mqtt: Boolean(env.MQTT_HOST && env.MQTT_USER && env.MQTT_PASS),
      });
    }

    if (url.pathname === "/api/publish" && request.method === "POST") {
      const err = checkAuth(request, env);
      if (err) return err;
      try {
        const report = await buildFullReport(env, "mqtt-publisher");
        const result = await publishToMqtt(env, report);
        return json({ ...result, stale: report.stale || false });
      } catch (error) {
        return json(mqttErrorBody(error), 503);
      }
    }

    if (url.pathname === "/api/wake" && (request.method === "POST" || request.method === "GET")) {
      const err = checkAuth(request, env);
      if (err) return err;
      try {
        const body = await parseWakeRequest(request, url, env);
        const result = await publishWakeToMqtt(env, body);
        return json(result);
      } catch (error) {
        return json(mqttErrorBody(error), 503);
      }
    }

    if (url.pathname !== "/api/market") {
      return json({ error: "not found" }, 404);
    }

    const err = checkAuth(request, env);
    if (err) return err;

    if (url.searchParams.get("mock") === "1") {
      return json(mockReport());
    }

    const ttl = Number(env.MARKET_CACHE_TTL_SEC || DEFAULTS.CACHE_TTL_SEC);
    const cacheKey = new Request(`${url.origin}/api/market:cache`);
    const cache = caches.default;
    const cached = await cache.match(cacheKey);
    if (cached) return cached;

    try {
      const report = await buildFullReport(env, "cloudflare-worker");
      const response = json(report, 200, {
        "Cache-Control": `public, max-age=${ttl}`,
      });
      ctx.waitUntil(cache.put(cacheKey, response.clone()));
      return response;
    } catch (error) {
      return json({ error: `${error.name || "Error"}: ${error.message || error}` }, 503);
    }
  },

  async scheduled(event, env, ctx) {
    ctx.waitUntil(
      (async () => {
        try {
          const report = await buildFullReport(env, "mqtt-publisher");
          const result = await publishToMqtt(env, report);
          console.log(`cron ${event.cron} publish ${JSON.stringify(result)}`);
        } catch (error) {
          console.error(`cron ${event.cron} failed: ${error.message || error}`);
          throw error;
        }
      })(),
    );
  },
};

function checkAuth(request, env) {
  const token = env.MARKET_AUTH_TOKEN || "";
  if (token && request.headers.get("X-RLCD-Token") !== token) {
    return json({ error: "invalid or missing token" }, 401);
  }
  return null;
}

function mqttErrorBody(error) {
  const message = `${error.name || "Error"}: ${error.message || error}`;
  const hint =
    String(error?.message || "").includes("mqtt connect timeout") ||
    String(error?.message || "").includes("connection closed")
      ? "Check Tailscale Funnel on VPS: sudo tailscale funnel status; restart with sudo tailscale funnel --bg --yes --tls-terminated-tcp=443 tcp://127.0.0.1:1883"
      : undefined;
  return hint ? { error: message, hint } : { error: message };
}

function quote(symbol, name, price, currency, source, marketOpen = true) {
  return { symbol, name, price, currency, source, market_open: marketOpen };
}

async function buildFullReport(env, source) {
  const failed = [];
  const out = {};
  const weatherFallback = {
    temp_c: null,
    code: null,
    condition: "N/A",
    icon: "",
    city: env.RLCD_WEATHER_CITY || DEFAULTS.WEATHER_CITY,
  };

  const results = await Promise.allSettled([
    fetchBtc(env),
    fetchShanghai(env),
    fetchEth(),
    fetchCsi2000(),
    fetchSp500(),
    fetchNdx(),
    fetchWeather(env),
  ]);
  const keys = ["btc", "shanghai", "eth", "csi2000", "sp500", "ndx", "weather"];
  const fallbacks = {
    eth: PLACEHOLDER_QUOTES.eth,
    csi2000: PLACEHOLDER_QUOTES.csi2000,
    sp500: PLACEHOLDER_QUOTES.sp500,
    ndx: PLACEHOLDER_QUOTES.ndx,
    weather: weatherFallback,
  };

  for (let i = 0; i < keys.length; i++) {
    const key = keys[i];
    const result = results[i];
    if (result.status === "fulfilled") {
      out[key] = result.value;
      continue;
    }
    failed.push(key);
    console.warn(`fetch ${key} failed: ${result.reason?.message || result.reason}`);
    if (key === "btc" || key === "shanghai") {
      throw new Error(`${key}: ${result.reason?.message || result.reason}`);
    }
    out[key] = fallbacks[key];
  }

  const report = {
    updated_at: new Date().toISOString(),
    source,
    ...out,
  };
  if (failed.length) {
    report.stale = true;
    report.error = `partial fetch: ${failed.join(", ")}`;
  }
  return report;
}

function mqttConnection(env) {
  const host = env.MQTT_HOST;
  const user = env.MQTT_USER;
  const pass = env.MQTT_PASS;
  const port = env.MQTT_PORT || DEFAULTS.MQTT_PORT;
  const portNum = Number(port);
  const tls =
    env.MQTT_TLS === "1" ||
    env.MQTT_TLS === "true" ||
    portNum === 443 ||
    portNum === 8883;

  if (!host || !user || !pass) {
    return { ok: false, skipped: true, reason: "MQTT_HOST/USER/PASS not configured" };
  }

  return { ok: true, host, user, pass, port, tls };
}

async function publishToMqtt(env, report) {
  const conn = mqttConnection(env);
  if (!conn.ok) return conn;

  const topic = env.MQTT_TOPIC || DEFAULTS.MQTT_TOPIC;
  await mqttPublish({
    host: conn.host,
    port: conn.port,
    user: conn.user,
    pass: conn.pass,
    topic,
    tls: conn.tls,
    payload: JSON.stringify(report),
  });

  return {
    ok: true,
    topic,
    btc: report.btc.price,
    sh: report.shanghai.price,
    stale: Boolean(report.stale),
  };
}

async function parseWakeRequest(request, url, env) {
  const body = {};
  if (request.method === "POST") {
    const ct = request.headers.get("content-type") || "";
    if (ct.includes("application/json")) {
      const raw = await request.json();
      if (raw && typeof raw === "object" && !Array.isArray(raw)) {
        Object.assign(body, raw);
      }
    }
  } else {
    const target = url.searchParams.get("target") || url.searchParams.get("ip");
    if (target) body.target = target;
    const wakeAll = url.searchParams.get("wake_all");
    if (wakeAll === "1" || wakeAll === "true" || wakeAll === "yes") {
      body.wake_all = true;
    }
  }

  const defaultTarget = env.WAKE_DEFAULT_TARGET || env.RLCD_WAKE_DEFAULT_TARGET || "";
  if (!body.target && !body.ip && defaultTarget) {
    body.target = defaultTarget;
  }
  return body;
}

async function publishWakeToMqtt(env, body) {
  const conn = mqttConnection(env);
  if (!conn.ok) return conn;

  const topic = env.WAKE_MQTT_TOPIC || DEFAULTS.WAKE_MQTT_TOPIC;
  const payload = Object.keys(body).length ? JSON.stringify(body) : "";
  await mqttPublish({
    host: conn.host,
    port: conn.port,
    user: conn.user,
    pass: conn.pass,
    topic,
    tls: conn.tls,
    payload,
  });

  return { ok: true, topic, payload: body };
}

function mockReport() {
  const q = (symbol, name, price, currency) => ({
    symbol,
    name,
    price,
    change: -8.84,
    change_percent: -0.28,
    open: price,
    high: price * 1.01,
    low: price * 0.99,
    volume: 242000000.0,
    turnover: 338000000000.0,
    currency,
    source: "mock",
    market_open: true,
  });
  return {
    updated_at: new Date().toISOString(),
    source: "mock",
    btc: q("BTCUSDT", "Bitcoin", 108432.5, "USDT"),
    eth: q("ETHUSDT", "Ethereum", 3456.78, "USDT"),
    shanghai: q("000001", "SH INDEX", 3134.26, "CNY"),
    csi2000: q("932000", "CSI 2000", 2100.5, "CNY"),
    sp500: q("^GSPC", "S&P 500", 5200.1, "USD"),
    ndx: q("^NDX", "NDX 100", 18500.2, "USD"),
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

async function fetchEth() {
  try {
    return await fetchEthBinance();
  } catch (_) {
    return await fetchEthOkx();
  }
}

async function fetchEthBinance() {
  const symbol = "ETHUSDT";
  const url = `https://data-api.binance.vision/api/v3/ticker/24hr?symbol=${symbol}`;
  const d = await getJson(url);
  return {
    symbol,
    name: "Ethereum",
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

async function fetchEthOkx() {
  const url = "https://www.okx.com/api/v5/market/ticker?instId=ETH-USDT";
  const d = await getJson(url);
  const row = d.data[0];
  const last = Number(row.last);
  const open = Number(row.open24h);
  const change = last - open;
  return {
    symbol: "ETH-USDT",
    name: "Ethereum",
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

async function fetchCsi2000() {
  try {
    return await fetchCsi2000Eastmoney();
  } catch (_) {
    return await fetchCsi2000Sina();
  }
}

async function fetchCsi2000Eastmoney() {
  const url =
    "https://push2.eastmoney.com/api/qt/ulist.np/get" +
    "?fltt=2&invt=2&secids=2.932000&fields=f2,f3,f4,f12,f14,f15,f16,f17,f18";
  const response = await fetch(url, {
    headers: {
      "User-Agent": "Mozilla/5.0 rlcd-market-monitor/0.1",
      Referer: "https://quote.eastmoney.com/",
    },
    signal: AbortSignal.timeout(8000),
  });
  if (!response.ok) throw new Error(`eastmoney ${response.status}`);
  const d = await response.json();
  const row = d.data.diff[0];
  return {
    symbol: "932000",
    name: "CSI 2000",
    price: Number(row.f2 || 0),
    change: asNumber(row.f4),
    change_percent: asNumber(row.f3),
    open: asNumber(row.f17),
    high: asNumber(row.f15),
    low: asNumber(row.f16),
    currency: "CNY",
    source: "eastmoney",
    market_open: isCnMarketOpen(),
  };
}

async function fetchCsi2000Sina() {
  const response = await fetch("https://hq.sinajs.cn/list=si932000", {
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
  const open = asNumber(parts[1]);
  const prevClose = asNumber(parts[2]);
  const price = Number(parts[3] || 0);
  const high = asNumber(parts[4]);
  const low = asNumber(parts[5]);
  const volume = asNumber(parts[8]);
  const turnover = asNumber(parts[9]);
  const change = prevClose != null ? price - prevClose : null;
  const pct = prevClose != null && change != null ? (change / prevClose) * 100 : null;
  return {
    symbol: "932000",
    name: "CSI 2000",
    price,
    change,
    change_percent: pct,
    open,
    high,
    low,
    volume,
    turnover,
    currency: "CNY",
    source: "sina",
    market_open: isCnMarketOpen(),
  };
}

async function fetchUsQuote(symbol, name) {
  const encoded = encodeURIComponent(symbol);
  const url = `https://query1.finance.yahoo.com/v8/finance/chart/${encoded}?interval=1d&range=5d`;
  const d = await getJson(url);
  const result = d.chart.result[0];
  const meta = result.meta;
  const q = result.indicators.quote[0];
  const price = Number(meta.regularMarketPrice || 0);
  let prevClose = asNumber(meta.previousClose);
  if (prevClose == null) {
    const closes = (q.close || []).filter((c) => c != null);
    if (closes.length >= 2) prevClose = closes[closes.length - 2];
  }
  const high = asNumber(meta.regularMarketDayHigh);
  const low = asNumber(meta.regularMarketDayLow);
  const openPrice = q.open?.length ? q.open[q.open.length - 1] : null;
  const change =
    asNumber(meta.regularMarketChange) ?? (prevClose != null ? price - prevClose : null);
  const pct =
    asNumber(meta.regularMarketChangePercent) ??
    (prevClose != null && change != null ? (change / prevClose) * 100 : null);
  return {
    symbol,
    name,
    price,
    change,
    change_percent: pct,
    open: openPrice,
    high,
    low,
    currency: "USD",
    source: "yahoo",
    market_open: isUsMarketOpen(),
  };
}

async function fetchSp500() {
  return fetchUsQuote("^GSPC", "S&P 500");
}

async function fetchNdx() {
  return fetchUsQuote("^NDX", "NDX 100");
}

async function getJson(url, timeoutMs = 8000) {
  const response = await fetch(url, {
    headers: { "User-Agent": "Mozilla/5.0 rlcd-market-monitor/0.1" },
    signal: AbortSignal.timeout(timeoutMs),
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

function isUsMarketOpen() {
  const parts = new Intl.DateTimeFormat("en-US", {
    timeZone: "America/New_York",
    weekday: "short",
    hour: "2-digit",
    minute: "2-digit",
    hour12: false,
  }).formatToParts(new Date());
  const get = (type) => parts.find((p) => p.type === type)?.value || "";
  const weekday = get("weekday");
  if (weekday === "Sat" || weekday === "Sun") return false;
  const minutes = Number(get("hour")) * 60 + Number(get("minute"));
  return minutes >= 570 && minutes <= 960;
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
