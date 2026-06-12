#!/usr/bin/env bash
# Deploy Worker with MQTT_HOST/PORT/TLS from repo-root .env (not committed).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
if [[ -f "$ROOT/.env" ]]; then
  set -a
  # shellcheck disable=SC1091
  source "$ROOT/.env"
  set +a
fi
cd "$ROOT/cloudflare-worker"
ARGS=()
[[ -n "${MQTT_HOST:-}" ]] && ARGS+=(--var "MQTT_HOST:${MQTT_HOST}")
[[ -n "${MQTT_PORT:-}" ]] && ARGS+=(--var "MQTT_PORT:${MQTT_PORT}")
[[ -n "${MQTT_TLS:-}" ]] && ARGS+=(--var "MQTT_TLS:${MQTT_TLS}")
[[ -n "${MQTT_TOPIC:-}" ]] && ARGS+=(--var "MQTT_TOPIC:${MQTT_TOPIC}")
[[ -n "${WAKE_MQTT_TOPIC:-}" ]] && ARGS+=(--var "WAKE_MQTT_TOPIC:${WAKE_MQTT_TOPIC}")
TARGET="${WAKE_DEFAULT_TARGET:-${RLCD_WAKE_DEFAULT_TARGET:-}}"
[[ -n "${TARGET}" ]] && ARGS+=(--var "WAKE_DEFAULT_TARGET:${TARGET}")
npx wrangler deploy "${ARGS[@]}"
