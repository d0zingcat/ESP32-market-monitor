#!/usr/bin/env bash
# Install RLCD bridge daemon as a systemd --user service on Linux.
#
# Usage:  scripts/install-bridge-linux.sh
# Run from anywhere — it resolves paths relative to the repo root.

set -euo pipefail

REPO_ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
BRIDGE_DIR="$REPO_ROOT/bridge"
UNIT_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user"
UNIT_FILE="$UNIT_DIR/rlcd-market-bridge.service"

if [[ ! -d "$BRIDGE_DIR" ]]; then
    echo "error: $BRIDGE_DIR not found" >&2
    exit 1
fi

if ! command -v uv >/dev/null 2>&1; then
    echo "error: 'uv' not installed. See https://docs.astral.sh/uv/getting-started/installation/" >&2
    exit 1
fi

mkdir -p "$UNIT_DIR"

UV_BIN="$(command -v uv)"

cat > "$UNIT_FILE" <<EOF
[Unit]
Description=RLCD market bridge (BTC + Shanghai index -> HTTP JSON)
After=network-online.target
Wants=network-online.target

[Service]
Type=simple
WorkingDirectory=$BRIDGE_DIR
Environment=MARKET_HOST=127.0.0.1
Environment=MARKET_PORT=7777
ExecStart=$UV_BIN run python bridge.py
Restart=on-failure
RestartSec=5

[Install]
WantedBy=default.target
EOF

systemctl --user daemon-reload
systemctl --user enable --now rlcd-market-bridge.service

echo
echo "✓ Installed and started: $UNIT_FILE"
echo "  Status:  systemctl --user status rlcd-market-bridge"
echo "  Logs:    journalctl --user -u rlcd-market-bridge -f"
echo "  Test:    curl http://localhost:7777/api/market?mock=1 | jq"
echo
echo "If you want it to keep running after logout:"
echo "  loginctl enable-linger \$USER"
