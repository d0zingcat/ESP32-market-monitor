from __future__ import annotations

import os
import threading
import time
from contextlib import asynccontextmanager
from datetime import datetime, timezone

from fastapi import FastAPI, Header, HTTPException, Query
from fastapi.responses import JSONResponse

from schema import MarketReport, Quote, Weather
from sources.market import fetch_btc, fetch_shanghai
from sources.weather import fetch_weather


REFRESH_INTERVAL_SEC = int(os.environ.get("MARKET_REFRESH_SEC", "30"))
AUTH_TOKEN = os.environ.get("MARKET_AUTH_TOKEN") or None

_cache_lock = threading.Lock()
_cache: dict[str, object] = {"report": None, "ts": 0.0, "error": None}


def _build_live_report() -> MarketReport:
    return MarketReport(
        updated_at=datetime.now(timezone.utc),
        btc=fetch_btc(),
        shanghai=fetch_shanghai(),
        weather=fetch_weather(),
    )


def _get_cached() -> tuple[MarketReport | None, str | None]:
    with _cache_lock:
        return _cache.get("report"), _cache.get("error")


def _refresh_once() -> None:
    try:
        rep = _build_live_report()
        with _cache_lock:
            _cache.update(report=rep, ts=time.time(), error=None)
    except Exception as e:
        with _cache_lock:
            _cache["error"] = f"{type(e).__name__}: {e}"


def _refresher_loop() -> None:
    while True:
        _refresh_once()
        time.sleep(REFRESH_INTERVAL_SEC)


_refresher_started = False


def _start_refresher() -> None:
    global _refresher_started
    if _refresher_started:
        return
    _refresher_started = True
    threading.Thread(target=_refresher_loop, name="market-refresher", daemon=True).start()


@asynccontextmanager
async def lifespan(app: FastAPI):
    _start_refresher()
    yield


app = FastAPI(title="RLCD market bridge", version="0.1.0", lifespan=lifespan)


def _mock_report() -> MarketReport:
    now = datetime.now(timezone.utc)
    return MarketReport(
        updated_at=now,
        source="mock",
        btc=Quote(
            symbol="BTCUSDT",
            name="Bitcoin",
            price=108432.5,
            change=1420.2,
            change_percent=1.33,
            open=107012.3,
            high=109210.0,
            low=106580.4,
            volume=18342.0,
            turnover=1_985_000_000,
            currency="USDT",
            source="mock",
            market_open=True,
        ),
        shanghai=Quote(
            symbol="000001",
            name="上证指数",
            price=3134.26,
            change=-8.84,
            change_percent=-0.28,
            open=3140.12,
            high=3155.40,
            low=3125.02,
            volume=242_000_000,
            turnover=338_000_000_000,
            currency="CNY",
            source="mock",
            market_open=True,
        ),
        weather=Weather(temp_c=26.3, code=2, condition="Partly", icon="partly", city="SHANGHAI"),
    )


@app.get("/healthz")
def healthz():
    return {"ok": True, "cache_age_sec": int(time.time() - float(_cache.get("ts", 0.0) or 0))}


def _check_auth(token_header: str | None) -> None:
    if AUTH_TOKEN is None:
        return
    if token_header != AUTH_TOKEN:
        raise HTTPException(status_code=401, detail="invalid or missing token")


@app.get("/api/market")
def get_market(mock: int = Query(0), x_rlcd_token: str | None = Header(None)):
    _check_auth(x_rlcd_token)
    if mock:
        return _mock_report().model_dump(mode="json")
    rep, err = _get_cached()
    if rep is None:
        return JSONResponse(status_code=503, content={"error": err or "no data yet"})
    payload = rep.model_dump(mode="json")
    if err:
        payload["stale"] = True
        payload["error"] = err
    return payload


def main():
    import uvicorn

    host = os.environ.get("MARKET_HOST", "127.0.0.1")
    port = int(os.environ.get("MARKET_PORT", "7777"))
    uvicorn.run(app, host=host, port=port, log_level="info")


if __name__ == "__main__":
    main()
