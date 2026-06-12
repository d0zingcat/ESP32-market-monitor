from __future__ import annotations

import json
import os
import urllib.parse
import urllib.request
from datetime import datetime
from zoneinfo import ZoneInfo

from schema import Quote

BTC_SOURCE = os.environ.get("MARKET_BTC_SOURCE", "binance").lower()
BTC_SYMBOL = os.environ.get("MARKET_BTC_SYMBOL", "BTCUSDT").upper()
SH_INDEX_SECID = os.environ.get("MARKET_SH_INDEX_SECID", "1.000001")


def _get_json(url: str, timeout: int = 10) -> dict:
    req = urllib.request.Request(url, headers={"User-Agent": "Mozilla/5.0 rlcd-market-monitor/0.1"})
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return json.load(r)


def _as_float(v, scale: float = 1.0) -> float | None:
    if v in (None, "-", ""):
        return None
    try:
        return float(v) / scale
    except (TypeError, ValueError):
        return None


def fetch_btc() -> Quote:
    if BTC_SOURCE == "okx":
        try:
            return fetch_btc_okx()
        except Exception:
            return fetch_btc_binance()
    try:
        return fetch_btc_binance()
    except Exception:
        return fetch_btc_okx()


def fetch_btc_binance() -> Quote:
    params = urllib.parse.urlencode({"symbol": BTC_SYMBOL})
    url = f"https://data-api.binance.vision/api/v3/ticker/24hr?{params}"
    d = _get_json(url)
    return Quote(
        symbol=BTC_SYMBOL,
        name="Bitcoin",
        price=float(d["lastPrice"]),
        change=float(d["priceChange"]),
        change_percent=float(d["priceChangePercent"]),
        open=float(d["openPrice"]),
        high=float(d["highPrice"]),
        low=float(d["lowPrice"]),
        volume=float(d["volume"]),
        turnover=float(d.get("quoteVolume", 0) or 0),
        currency="USDT",
        source="binance",
        market_open=True,
    )


def fetch_btc_okx() -> Quote:
    inst = BTC_SYMBOL.replace("USDT", "-USDT")
    url = "https://www.okx.com/api/v5/market/ticker?" + urllib.parse.urlencode({"instId": inst})
    d = _get_json(url)
    row = d["data"][0]
    last = float(row["last"])
    open_24h = float(row["open24h"])
    change = last - open_24h
    pct = (change / open_24h * 100.0) if open_24h else 0.0
    return Quote(
        symbol=inst,
        name="Bitcoin",
        price=last,
        change=change,
        change_percent=pct,
        open=open_24h,
        high=float(row["high24h"]),
        low=float(row["low24h"]),
        volume=float(row["vol24h"]),
        turnover=float(row.get("volCcy24h", 0) or 0),
        currency="USDT",
        source="okx",
        market_open=True,
    )


def fetch_shanghai() -> Quote:
    try:
        return fetch_shanghai_eastmoney()
    except Exception:
        return fetch_shanghai_tencent()


def fetch_shanghai_eastmoney() -> Quote:
    fields = "f43,f44,f45,f46,f47,f48,f57,f58,f60,f169,f170"
    params = urllib.parse.urlencode({"secid": SH_INDEX_SECID, "fields": fields})
    url = f"https://push2.eastmoney.com/api/qt/stock/get?{params}"
    d = _get_json(url)
    row = d.get("data")
    if not row:
        raise RuntimeError("eastmoney empty data")
    price = _as_float(row.get("f43"), 100) or 0.0
    prev_close = _as_float(row.get("f60"), 100)
    change = _as_float(row.get("f169"), 100)
    pct = _as_float(row.get("f170"), 100)
    if change is None and prev_close is not None:
        change = price - prev_close
    if pct is None and prev_close:
        pct = change / prev_close * 100.0 if change is not None else None
    return Quote(
        symbol=str(row.get("f57") or "000001"),
        name=str(row.get("f58") or "上证指数"),
        price=price,
        change=change,
        change_percent=pct,
        open=_as_float(row.get("f46"), 100),
        high=_as_float(row.get("f44"), 100),
        low=_as_float(row.get("f45"), 100),
        volume=_as_float(row.get("f47")),
        turnover=_as_float(row.get("f48")),
        currency="CNY",
        source="eastmoney",
        market_open=_is_cn_market_open(),
    )


def fetch_shanghai_tencent() -> Quote:
    # Response format: v_sh000001="1~name~symbol~price~prev_close~open~vol~...~change~pct~high~low~...~turnover_wan~...";
    req = urllib.request.Request(
        "https://qt.gtimg.cn/q=sh000001",
        headers={"Referer": "https://finance.qq.com", "User-Agent": "Mozilla/5.0"},
    )
    with urllib.request.urlopen(req, timeout=10) as r:
        text = r.read().decode("gbk", "replace")
    payload = text.split('"')[1]
    parts = payload.split("~")

    def _f(i: int) -> float | None:
        return float(parts[i]) if len(parts) > i and parts[i] else None

    price = _f(3) or 0.0
    turnover_wan = _f(37)
    return Quote(
        symbol="000001",
        name="SH INDEX",
        price=price,
        change=_f(31),
        change_percent=_f(32),
        open=_f(5),
        high=_f(33),
        low=_f(34),
        volume=_f(6),
        turnover=turnover_wan * 10000 if turnover_wan is not None else None,
        currency="CNY",
        source="tencent",
        market_open=_is_cn_market_open(),
    )


def fetch_eth() -> Quote:
    symbol = "ETHUSDT"
    params = urllib.parse.urlencode({"symbol": symbol})
    url = f"https://data-api.binance.vision/api/v3/ticker/24hr?{params}"
    d = _get_json(url)
    return Quote(
        symbol=symbol,
        name="Ethereum",
        price=float(d["lastPrice"]),
        change=float(d["priceChange"]),
        change_percent=float(d["priceChangePercent"]),
        open=float(d["openPrice"]),
        high=float(d["highPrice"]),
        low=float(d["lowPrice"]),
        volume=float(d["volume"]),
        turnover=float(d.get("quoteVolume", 0) or 0),
        currency="USDT",
        source="binance",
        market_open=True,
    )


def fetch_csi2000_eastmoney() -> Quote:
    # Eastmoney ulist API; fields: f2=price f3=pct f4=change f15=high f16=low f17=open f18=prev_close
    url = ("https://push2.eastmoney.com/api/qt/ulist.np/get"
           "?fltt=2&invt=2&secids=2.932000&fields=f2,f3,f4,f12,f14,f15,f16,f17,f18")
    req = urllib.request.Request(
        url,
        headers={
            "User-Agent": "Mozilla/5.0 rlcd-market-monitor/0.1",
            "Referer": "https://quote.eastmoney.com/",
        },
    )
    with urllib.request.urlopen(req, timeout=10) as r:
        d = json.load(r)
    row = d["data"]["diff"][0]
    price = float(row.get("f2") or 0)
    return Quote(
        symbol="932000",
        name="CSI 2000",
        price=price,
        change=_as_float(row.get("f4")),
        change_percent=_as_float(row.get("f3")),
        open=_as_float(row.get("f17")),
        high=_as_float(row.get("f15")),
        low=_as_float(row.get("f16")),
        currency="CNY",
        source="eastmoney",
        market_open=_is_cn_market_open(),
    )


def fetch_csi2000_sina() -> Quote:
    # si932000: name, open, prev_close, price, high, low, ..., volume, turnover, ...
    req = urllib.request.Request(
        "https://hq.sinajs.cn/list=si932000",
        headers={"Referer": "https://finance.sina.com.cn", "User-Agent": "Mozilla/5.0"},
    )
    with urllib.request.urlopen(req, timeout=10) as r:
        text = r.read().decode("gbk", "replace")
    payload = text.split('"')[1]
    parts = payload.split(",")

    def _f(i: int) -> float | None:
        return float(parts[i]) if len(parts) > i and parts[i] else None

    price = _f(3) or 0.0
    prev_close = _f(2)
    change = (price - prev_close) if prev_close is not None else None
    pct = (change / prev_close * 100.0) if change is not None and prev_close else None
    return Quote(
        symbol="932000",
        name="CSI 2000",
        price=price,
        change=change,
        change_percent=pct,
        open=_f(1),
        high=_f(4),
        low=_f(5),
        volume=_f(8),
        turnover=_f(9),
        currency="CNY",
        source="sina",
        market_open=_is_cn_market_open(),
    )


def fetch_csi2000() -> Quote:
    try:
        return fetch_csi2000_eastmoney()
    except Exception:
        return fetch_csi2000_sina()


def fetch_us_quote(symbol: str, name: str) -> Quote:
    encoded = urllib.parse.quote(symbol)
    url = f"https://query1.finance.yahoo.com/v8/finance/chart/{encoded}?interval=1d&range=5d"
    req = urllib.request.Request(url, headers={"User-Agent": "Mozilla/5.0 rlcd-market-monitor/0.1"})
    with urllib.request.urlopen(req, timeout=10) as r:
        d = json.load(r)
    result = d["chart"]["result"][0]
    meta = result["meta"]
    q = result["indicators"]["quote"][0]

    price = float(meta.get("regularMarketPrice") or 0)
    prev_close = _as_float(meta.get("previousClose"))
    if prev_close is None:
        closes = [c for c in (q.get("close") or []) if c is not None]
        if len(closes) >= 2:
            prev_close = float(closes[-2])
    high = _as_float(meta.get("regularMarketDayHigh"))
    low = _as_float(meta.get("regularMarketDayLow"))
    opens = q.get("open") or []
    open_price = float(opens[-1]) if opens and opens[-1] is not None else None
    change = _as_float(meta.get("regularMarketChange"))
    if change is None and prev_close is not None:
        change = price - prev_close
    pct = _as_float(meta.get("regularMarketChangePercent"))
    if pct is None and prev_close and change is not None:
        pct = change / prev_close * 100.0
    return Quote(
        symbol=symbol,
        name=name,
        price=price,
        change=change,
        change_percent=pct,
        open=open_price,
        high=high,
        low=low,
        currency="USD",
        source="yahoo",
        market_open=_is_us_market_open(),
    )


def fetch_sp500() -> Quote:
    return fetch_us_quote("^GSPC", "S&P 500")


def fetch_ndx() -> Quote:
    return fetch_us_quote("^NDX", "NDX 100")


def _is_cn_market_open() -> bool:
    now = datetime.now(ZoneInfo("Asia/Shanghai"))
    if now.weekday() >= 5:
        return False
    minutes = now.hour * 60 + now.minute
    return (9 * 60 + 30 <= minutes <= 11 * 60 + 30) or (13 * 60 <= minutes <= 15 * 60)


def _is_us_market_open() -> bool:
    now = datetime.now(ZoneInfo("America/New_York"))
    if now.weekday() >= 5:
        return False
    minutes = now.hour * 60 + now.minute
    return 9 * 60 + 30 <= minutes <= 16 * 60
