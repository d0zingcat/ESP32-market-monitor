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
        return fetch_shanghai_sina()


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


def fetch_shanghai_sina() -> Quote:
    req = urllib.request.Request(
        "https://hq.sinajs.cn/list=s_sh000001",
        headers={"Referer": "https://finance.sina.com.cn", "User-Agent": "Mozilla/5.0"},
    )
    with urllib.request.urlopen(req, timeout=10) as r:
        text = r.read().decode("gbk", "replace")
    payload = text.split('"', 2)[1]
    parts = payload.split(",")
    name = parts[0] if len(parts) > 0 else "SH INDEX"
    price = float(parts[1]) if len(parts) > 1 and parts[1] else 0.0
    change = float(parts[2]) if len(parts) > 2 and parts[2] else 0.0
    pct = float(parts[3]) if len(parts) > 3 and parts[3] else 0.0
    volume = float(parts[4]) if len(parts) > 4 and parts[4] else 0.0
    turnover = float(parts[5]) * 10000.0 if len(parts) > 5 and parts[5] else 0.0
    return Quote(
        symbol="000001",
        name=name,
        price=price,
        change=change,
        change_percent=pct,
        volume=volume,
        turnover=turnover,
        currency="CNY",
        source="sina",
        market_open=_is_cn_market_open(),
    )


def _is_cn_market_open() -> bool:
    now = datetime.now(ZoneInfo("Asia/Shanghai"))
    if now.weekday() >= 5:
        return False
    minutes = now.hour * 60 + now.minute
    return (9 * 60 + 30 <= minutes <= 11 * 60 + 30) or (13 * 60 <= minutes <= 15 * 60)
