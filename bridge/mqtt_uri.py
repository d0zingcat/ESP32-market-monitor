"""Parse MQTT broker URIs with TLS safety checks."""
from __future__ import annotations

from urllib.parse import urlparse

# Hosts that reject plain mqtt:// on the public internet (add your broker hostname if needed).
_TLS_ONLY_HOSTS: frozenset[str] = frozenset()


def parse_broker_uri(uri: str) -> tuple[str, int, bool]:
    parsed = urlparse(uri)
    scheme = parsed.scheme or "mqtt"
    if scheme not in ("mqtt", "mqtts"):
        raise ValueError(f"unsupported MQTT scheme: {scheme!r} (use mqtt:// or mqtts://)")

    host = parsed.hostname or "127.0.0.1"
    port = parsed.port or (8883 if scheme == "mqtts" else 1883)
    use_tls = scheme == "mqtts"

    if port == 8883 and not use_tls:
        raise ValueError(
            f"port 8883 requires mqtts:// (TLS); got plain {uri!r}. "
            "Example: mqtts://your-broker.example.com:8883"
        )
    if host in _TLS_ONLY_HOSTS and not use_tls:
        raise ValueError(
            f"broker {host!r} only accepts TLS; use mqtts://{host}:8883"
        )

    return host, port, use_tls
