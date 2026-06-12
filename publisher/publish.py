#!/usr/bin/env python3
from __future__ import annotations

import json
import os
import sys
import time
from datetime import datetime, timezone
from pathlib import Path
from typing import Callable, TypeVar
import ssl

import paho.mqtt.client as mqtt

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "bridge"))

from env_loader import load_dotenv
from mqtt_uri import parse_broker_uri

load_dotenv()
from schema import MarketReport, Quote, Weather
from sources.market import fetch_btc, fetch_eth, fetch_shanghai, fetch_csi2000, fetch_sp500, fetch_ndx
from sources.weather import fetch_weather

BROKER = os.environ.get("MQTT_BROKER", "mqtt://127.0.0.1:1883")
USER = os.environ.get("MQTT_USER") or None
PASS = os.environ.get("MQTT_PASS") or None
TOPIC = os.environ.get("MQTT_TOPIC", "rlcd/market/report")
QOS = int(os.environ.get("MQTT_QOS", "1"))
RETAIN = os.environ.get("MQTT_RETAIN", "true").lower() in ("1", "true", "yes")
INTERVAL = int(os.environ.get("MARKET_REFRESH_SEC", "30"))

T = TypeVar("T")
_last_report: MarketReport | None = None
_failed_fields: list[str] = []

_PLACEHOLDER_QUOTES: dict[str, Quote] = {
    "eth": Quote(symbol="ETHUSDT", name="Ethereum", price=0, currency="USDT", source="unavailable"),
    "csi2000": Quote(symbol="932000", name="CSI 2000", price=0, currency="CNY", source="unavailable"),
    "sp500": Quote(symbol="^GSPC", name="S&P 500", price=0, currency="USD", source="unavailable"),
    "ndx": Quote(symbol="^NDX", name="NDX 100", price=0, currency="USD", source="unavailable"),
}


def _fetch_field(name: str, fn: Callable[[], T], out: dict[str, T], required: bool = False) -> None:
    global _failed_fields
    try:
        out[name] = fn()
    except Exception as exc:
        _failed_fields.append(name)
        print(f"fetch {name} failed: {exc}", flush=True)
        if _last_report is not None:
            cached = getattr(_last_report, name)
            if cached is not None:
                out[name] = cached
                return
        if required:
            return
        if name in _PLACEHOLDER_QUOTES:
            out[name] = _PLACEHOLDER_QUOTES[name]  # type: ignore[assignment]
        elif name == "weather":
            out[name] = Weather(city="SHANGHAI", condition="N/A")  # type: ignore[assignment]


def build_report() -> tuple[MarketReport, bool]:
    """Build report; reuse last-good values for failed fields. Returns (report, stale)."""
    global _last_report, _failed_fields
    _failed_fields = []
    fields: dict[str, object] = {}

    _fetch_field("btc", fetch_btc, fields, required=True)
    _fetch_field("eth", fetch_eth, fields)
    _fetch_field("shanghai", fetch_shanghai, fields, required=True)
    _fetch_field("csi2000", fetch_csi2000, fields)
    _fetch_field("sp500", fetch_sp500, fields)
    _fetch_field("ndx", fetch_ndx, fields)
    _fetch_field("weather", fetch_weather, fields)

    if "btc" not in fields or "shanghai" not in fields:
        raise RuntimeError(f"missing required quotes after fallback: {_failed_fields}")

    report = MarketReport(
        updated_at=datetime.now(timezone.utc),
        source="mqtt-publisher",
        btc=fields["btc"],  # type: ignore[arg-type]
        eth=fields["eth"],  # type: ignore[arg-type]
        shanghai=fields["shanghai"],  # type: ignore[arg-type]
        csi2000=fields["csi2000"],  # type: ignore[arg-type]
        sp500=fields["sp500"],  # type: ignore[arg-type]
        ndx=fields["ndx"],  # type: ignore[arg-type]
        weather=fields.get("weather"),  # type: ignore[arg-type]
    )
    stale = bool(_failed_fields)
    _last_report = report
    return report, stale


def connect_client() -> mqtt.Client:
    host, port, use_tls = parse_broker_uri(BROKER)

    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
    if USER:
        client.username_pw_set(USER, PASS)
    if use_tls:
        client.tls_set(cert_reqs=ssl.CERT_REQUIRED)
    client.connect(host, port)
    client.loop_start()
    return client


def main() -> None:
    client = connect_client()
    print(f"publishing to {TOPIC} every {INTERVAL}s via {BROKER}", flush=True)

    while True:
        try:
            report, stale = build_report()
            payload = report.model_dump(mode="json")
            if stale:
                payload["stale"] = True
                payload["error"] = f"partial fetch: {', '.join(_failed_fields)}"
            client.publish(TOPIC, json.dumps(payload), qos=QOS, retain=RETAIN).wait_for_publish()
            flag = " (stale)" if stale else ""
            print(
                f"published btc={payload['btc']['price']} sh={payload['shanghai']['price']}{flag}",
                flush=True,
            )
        except Exception as exc:
            print(f"publish error: {exc}", flush=True)
        time.sleep(INTERVAL)


if __name__ == "__main__":
    main()
