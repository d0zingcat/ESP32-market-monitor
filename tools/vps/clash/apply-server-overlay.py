#!/usr/bin/env python3
"""Merge local-server.yaml into /opt/clash/config.yaml without reformatting the whole file."""

from __future__ import annotations

import pathlib
import re
import shutil
import subprocess
import sys
from datetime import datetime

import yaml

ROOT = pathlib.Path("/opt/clash")
CONFIG = ROOT / "config.yaml"
OVERLAY = ROOT / "local-server.yaml"
MIHOMO = ROOT / "mihomo"


def _scalar(value) -> str:
    if isinstance(value, bool):
        return "true" if value else "false"
    if isinstance(value, (int, float)):
        return str(value)
    if isinstance(value, str):
        if value.startswith("'") or value.startswith('"'):
            return value
        if re.search(r"[:\s#'\"]", value):
            return repr(value)
        return value
    raise TypeError(f"unsupported scalar: {value!r}")


def render_block(key: str, data: dict) -> str:
    lines = [f"{key}:"]

    def walk(prefix: str, node: dict) -> None:
        for name, value in node.items():
            if isinstance(value, dict):
                lines.append(f"{prefix}{name}:")
                walk(prefix + "  ", value)
            elif isinstance(value, list):
                lines.append(f"{prefix}{name}:")
                for item in value:
                    if isinstance(item, str) and (":" in item or "/" in item):
                        lines.append(f'{prefix}  - "{item}"')
                    else:
                        lines.append(f"{prefix}  - {_scalar(item)}")
            else:
                lines.append(f"{prefix}{name}: {_scalar(value)}")

    walk("  ", data)
    return "\n".join(lines) + "\n"


def replace_top_level_section(text: str, key: str, new_block: str) -> str:
    pattern = re.compile(rf"^{re.escape(key)}:\n(?:[ \t].*\n)*", re.MULTILINE)
    match = pattern.search(text)
    if not match:
        raise SystemExit(f"section '{key}' not found in {CONFIG}")
    return text[: match.start()] + new_block + text[match.end() :]


def main() -> int:
    if not CONFIG.is_file():
        print(f"missing {CONFIG}", file=sys.stderr)
        return 1
    if not OVERLAY.is_file():
        print(f"missing {OVERLAY}", file=sys.stderr)
        return 1

    overlay = yaml.safe_load(OVERLAY.read_text()) or {}
    if not overlay:
        print("overlay is empty", file=sys.stderr)
        return 1

    text = CONFIG.read_text()
    stamp = datetime.now().strftime("%Y%m%d-%H%M%S")
    backup = ROOT / "backups" / "config" / f"config.{stamp}.pre-overlay.yaml"
    backup.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(CONFIG, backup)

    for key, value in overlay.items():
        if not isinstance(value, dict):
            raise SystemExit(f"overlay.{key} must be a mapping")
        text = replace_top_level_section(text, key, render_block(key, value))

    CONFIG.write_text(text)

    if MIHOMO.is_file():
        result = subprocess.run([str(MIHOMO), "-t", "-d", str(ROOT)], capture_output=True, text=True)
        if result.returncode != 0:
            shutil.copy2(backup, CONFIG)
            print(result.stdout, file=sys.stderr)
            print(result.stderr, file=sys.stderr)
            print("config test failed; restored backup", file=sys.stderr)
            return 1

    print(f"applied {OVERLAY.name} -> {CONFIG.name} (backup: {backup.name})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
