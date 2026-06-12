#!/usr/bin/env python3
"""Publish a wake trigger to MQTT (for testing wake-agent)."""
from __future__ import annotations

import json
import os
import ssl
import sys
from pathlib import Path

import paho.mqtt.client as mqtt

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "bridge"))
from env_loader import load_dotenv
from mqtt_uri import parse_broker_uri

load_dotenv()

BROKER = os.environ.get("MQTT_BROKER", "mqtts://your-node.your-tailnet.ts.net:443")
USER = os.environ.get("MQTT_USER") or None
PASS = os.environ.get("MQTT_PASS") or None
TOPIC = os.environ.get("WAKE_MQTT_TOPIC", "rlcd/wake/trigger")


def main() -> None:
    payload: dict = {}
    if len(sys.argv) > 1:
        arg = sys.argv[1]
        if arg.startswith("{"):
            payload = json.loads(arg)
        else:
            payload = {"target": arg}

    host, port, use_tls = parse_broker_uri(BROKER)

    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
    if USER:
        client.username_pw_set(USER, PASS)
    if use_tls:
        client.tls_set(cert_reqs=ssl.CERT_REQUIRED)
    client.connect(host, port)
    client.loop_start()

    body = json.dumps(payload) if payload else ""
    client.publish(TOPIC, body, qos=1).wait_for_publish()
    client.loop_stop()
    client.disconnect()
    print(f"published to {TOPIC}: {body or '(empty)'}", flush=True)


if __name__ == "__main__":
    main()
