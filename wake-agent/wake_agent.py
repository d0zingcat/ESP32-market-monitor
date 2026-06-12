#!/usr/bin/env python3
from __future__ import annotations

import json
import os
import ssl
import sys
import threading
import time
from pathlib import Path

import paho.mqtt.client as mqtt

from lan import WakeReport, wake_lan

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "bridge"))
from env_loader import load_dotenv
from mqtt_uri import parse_broker_uri

load_dotenv()

BROKER = os.environ.get("MQTT_BROKER", "mqtts://your-node.your-tailnet.ts.net:443")
USER = os.environ.get("MQTT_USER") or None
PASS = os.environ.get("MQTT_PASS") or None
TOPIC = os.environ.get("WAKE_MQTT_TOPIC", "rlcd/wake/trigger")
SUBNET = os.environ.get("WAKE_SUBNET") or None
WAKE_ALL = os.environ.get("WAKE_ALL", "false").lower() in ("1", "true", "yes")
WORKERS = int(os.environ.get("WAKE_SCAN_WORKERS", "64"))
PING_TIMEOUT = float(os.environ.get("WAKE_PING_TIMEOUT_SEC", "0.35"))

_lock = threading.Lock()
_busy = False


def _parse_payload(payload: bytes) -> dict:
    if not payload:
        return {}
    try:
        text = payload.decode("utf-8").strip()
    except UnicodeDecodeError:
        return {}
    if not text:
        return {}
    try:
        data = json.loads(text)
        return data if isinstance(data, dict) else {}
    except json.JSONDecodeError:
        return {}


def _run_wake(body: dict) -> WakeReport:
    target = body.get("target") or body.get("ip")
    wake_all = bool(body.get("wake_all", WAKE_ALL))
    subnet = body.get("subnet") or SUBNET

    return wake_lan(
        subnet=subnet,
        target_ip=target,
        wake_all=wake_all,
        workers=WORKERS,
        ping_timeout_sec=PING_TIMEOUT,
    )


def _format_report(report: WakeReport) -> str:
    names = []
    for host in report.candidates:
        label = host.ip
        if host.mac:
            label += f" ({host.mac})"
        if host.is_apple:
            label += " [apple]"
        names.append(label)
    return (
        f"scan={report.scanned} candidates={len(report.candidates)} "
        f"woken={len(report.woken)} -> {', '.join(names) if names else '-'}"
    )


def _handle_wake(trigger: str, body: dict) -> None:
    global _busy
    with _lock:
        if _busy:
            print(f"[wake] skip ({trigger}): previous run still in progress", flush=True)
            return
        _busy = True

    started = time.monotonic()
    try:
        print(f"[wake] start ({trigger}) body={body or '{}'}", flush=True)
        report = _run_wake(body)
        elapsed = time.monotonic() - started
        print(f"[wake] done in {elapsed:.1f}s {_format_report(report)}", flush=True)
    except Exception as exc:
        print(f"[wake] error ({trigger}): {exc}", flush=True)
    finally:
        with _lock:
            _busy = False


def _on_message(client: mqtt.Client, userdata, msg: mqtt.MQTTMessage) -> None:
    body = _parse_payload(msg.payload)
    threading.Thread(
        target=_handle_wake,
        args=(f"mqtt:{msg.topic}", body),
        name="wake-worker",
        daemon=True,
    ).start()


def connect_client() -> mqtt.Client:
    host, port, use_tls = parse_broker_uri(BROKER)

    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
    if USER:
        client.username_pw_set(USER, PASS)
    if use_tls:
        client.tls_set(cert_reqs=ssl.CERT_REQUIRED)
    client.on_message = _on_message
    client.connect(host, port)
    client.subscribe(TOPIC, qos=1)
    return client


def main() -> None:
    if len(sys.argv) > 1 and sys.argv[1] == "--once":
        body = {}
        if len(sys.argv) > 2:
            body = {"target": sys.argv[2]}
        report = _run_wake(body)
        print(_format_report(report), flush=True)
        return

    client = connect_client()
    client.loop_start()
    print(
        f"wake-agent listening on {TOPIC} via {BROKER} "
        f"(subnet={SUBNET or 'auto'}, wake_all={WAKE_ALL})",
        flush=True,
    )
    try:
        while True:
            time.sleep(3600)
    except KeyboardInterrupt:
        print("bye", flush=True)
    finally:
        client.loop_stop()
        client.disconnect()


if __name__ == "__main__":
    main()
