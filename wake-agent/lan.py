from __future__ import annotations

import ipaddress
import platform
import re
import socket
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor, as_completed
from dataclasses import dataclass
from typing import Iterable

# Common Apple OUI prefixes (first 3 octets). Not exhaustive but covers most Macs/iPhones.
APPLE_OUI_PREFIXES: frozenset[str] = frozenset(
    {
        "00:03:93",
        "00:05:02",
        "00:0a:27",
        "00:0a:95",
        "00:0d:93",
        "00:10:fa",
        "00:11:24",
        "00:14:51",
        "00:16:cb",
        "00:17:f2",
        "00:19:e3",
        "00:1b:63",
        "00:1c:b3",
        "00:1d:4f",
        "00:1e:52",
        "00:1e:c2",
        "00:1f:5b",
        "00:1f:f3",
        "00:21:e9",
        "00:22:41",
        "00:23:12",
        "00:23:32",
        "00:23:6c",
        "00:23:df",
        "00:24:36",
        "00:25:00",
        "00:25:4b",
        "00:25:bc",
        "00:26:08",
        "00:26:4a",
        "00:26:b0",
        "00:26:bb",
        "00:30:65",
        "00:3d:e8",
        "00:50:e4",
        "00:56:cd",
        "00:61:71",
        "00:6d:52",
        "00:7d:60",
        "00:88:65",
        "00:8a:76",
        "00:a0:40",
        "00:c6:10",
        "00:cd:fe",
        "00:f4:b9",
        "04:0c:ce",
        "04:15:52",
        "04:1e:64",
        "04:48:9a",
        "04:52:f3",
        "04:54:53",
        "04:69:f8",
        "04:d3:cf",
        "04:db:56",
        "04:f7:e4",
        "08:66:98",
        "08:6d:41",
        "08:70:45",
        "0c:3e:9f",
        "0c:4d:e9",
        "0c:74:c2",
        "0c:bc:9f",
        "10:1c:0c",
        "10:93:e9",
        "14:10:9f",
        "14:7d:da",
        "14:8f:40",
        "18:34:51",
        "18:65:90",
        "18:af:61",
        "1c:1a:c0",
        "1c:ab:a7",
        "20:78:f0",
        "24:a0:74",
        "28:0b:5c",
        "28:37:37",
        "28:cf:e9",
        "28:e0:2c",
        "28:e7:cf",
        "2c:1f:23",
        "2c:be:08",
        "30:10:e4",
        "34:15:9e",
        "34:36:3b",
        "34:c0:59",
        "38:ca:da",
        "3c:07:54",
        "3c:15:c2",
        "40:30:04",
        "40:33:1a",
        "40:a6:d9",
        "44:fb:42",
        "48:a9:1c",
        "4c:32:75",
        "50:32:37",
        "54:26:96",
        "54:72:4f",
        "58:b0:35",
        "5c:95:ae",
        "5c:97:f3",
        "60:03:08",
        "60:69:44",
        "60:f8:1d",
        "64:20:9f",
        "64:a3:cb",
        "64:b9:e8",
        "68:5b:35",
        "68:96:7b",
        "68:a8:28",
        "6c:40:08",
        "6c:94:66",
        "70:56:81",
        "70:70:0d",
        "70:cd:60",
        "74:e2:f5",
        "78:31:c1",
        "78:4f:43",
        "7c:01:91",
        "7c:6d:62",
        "7c:d1:c3",
        "80:be:05",
        "80:e6:50",
        "84:38:35",
        "84:85:06",
        "84:fc:fe",
        "88:63:df",
        "8c:2d:aa",
        "8c:85:90",
        "90:84:0d",
        "90:b0:ed",
        "94:e9:6a",
        "98:01:a7",
        "98:10:e8",
        "98:ca:33",
        "9c:04:eb",
        "9c:20:7b",
        "9c:f3:87",
        "a0:99:9b",
        "a4:5e:60",
        "a4:83:e7",
        "a4:d1:8c",
        "a8:20:66",
        "a8:5c:2c",
        "a8:86:dd",
        "a8:be:27",
        "ac:1f:74",
        "ac:29:3a",
        "ac:bc:32",
        "b0:34:95",
        "b0:65:bd",
        "b4:f0:ab",
        "b8:17:c2",
        "b8:53:ac",
        "b8:c7:5d",
        "bc:3b:af",
        "bc:52:b7",
        "bc:92:6b",
        "c0:63:94",
        "c0:ce:cd",
        "c8:2a:14",
        "c8:33:4b",
        "c8:69:cd",
        "c8:6f:1d",
        "cc:08:8d",
        "cc:25:ef",
        "cc:29:f5",
        "d0:03:4b",
        "d0:23:db",
        "d0:a6:37",
        "d4:61:9d",
        "d8:1d:72",
        "d8:30:62",
        "d8:a2:5e",
        "d8:bb:2c",
        "dc:2b:61",
        "dc:37:45",
        "dc:86:d8",
        "e0:5f:45",
        "e0:ac:cb",
        "e0:b9:ba",
        "e0:c7:67",
        "e4:25:e7",
        "e4:8b:7f",
        "e4:ce:8f",
        "e8:06:88",
        "e8:80:2e",
        "ec:35:86",
        "f0:18:98",
        "f0:99:bf",
        "f0:b4:79",
        "f0:c1:f1",
        "f0:d1:a9",
        "f4:0f:24",
        "f4:f1:5a",
        "f4:f9:51",
        "f8:1e:df",
        "f8:27:93",
        "fc:25:3f",
        "fc:d8:48",
    }
)

WAKE_PORTS = (9, 22, 80, 445, 548, 5900, 7000)
ARP_RE_MACOS = re.compile(
    r"\((?P<ip>\d+\.\d+\.\d+\.\d+)\)\s+at\s+(?P<mac>(?:[0-9a-f]{1,2}:){5}[0-9a-f]{1,2})",
    re.IGNORECASE,
)
ARP_RE_LINUX = re.compile(
    r"(?P<ip>\d+\.\d+\.\d+\.\d+)\s+dev\s+\S+\s+lladdr\s+(?P<mac>(?:[0-9a-f]{1,2}:){5}[0-9a-f]{1,2})",
    re.IGNORECASE,
)


@dataclass(frozen=True)
class LanHost:
    ip: str
    mac: str | None = None

    @property
    def is_apple(self) -> bool:
        if not self.mac:
            return False
        prefix = ":".join(self.mac.lower().split(":")[:3])
        return prefix in APPLE_OUI_PREFIXES


@dataclass
class WakeReport:
    scanned: int
    candidates: list[LanHost]
    woken: list[str]


def detect_local_network(cidr: str | None = None) -> ipaddress.IPv4Network:
    if cidr:
        return ipaddress.IPv4Network(cidr, strict=False)

    probe = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        probe.connect(("8.8.8.8", 80))
        local_ip = probe.getsockname()[0]
    finally:
        probe.close()

    # Default /24 — override with WAKE_SUBNET if your LAN uses another mask.
    return ipaddress.IPv4Network(f"{local_ip.rsplit('.', 1)[0]}.0/24", strict=False)


def _ping_once(ip: str, timeout_sec: float) -> bool:
    system = platform.system().lower()
    if system == "windows":
        cmd = ["ping", "-n", "1", "-w", str(int(timeout_sec * 1000)), ip]
    elif system == "darwin":
        ms = max(1, int(timeout_sec * 1000))
        cmd = ["ping", "-c", "1", "-W", str(ms), ip]
    else:
        cmd = ["ping", "-c", "1", "-W", str(max(1, int(timeout_sec))), ip]

    try:
        proc = subprocess.run(
            cmd,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            timeout=timeout_sec + 1.0,
            check=False,
        )
        return proc.returncode == 0
    except (OSError, subprocess.TimeoutExpired):
        return False


def ping_sweep(network: ipaddress.IPv4Network, *, workers: int = 64, timeout_sec: float = 0.35) -> set[str]:
    hosts = [str(ip) for ip in network.hosts()]
    alive: set[str] = set()
    with ThreadPoolExecutor(max_workers=workers) as pool:
        futures = {pool.submit(_ping_once, ip, timeout_sec): ip for ip in hosts}
        for fut in as_completed(futures):
            ip = futures[fut]
            try:
                if fut.result():
                    alive.add(ip)
            except Exception:
                pass
    return alive


def read_arp_table() -> dict[str, str]:
    system = platform.system().lower()
    table: dict[str, str] = {}

    if system == "linux":
        try:
            text = subprocess.check_output(["ip", "neigh"], text=True, timeout=5)
        except (OSError, subprocess.CalledProcessError, subprocess.TimeoutExpired):
            return table
        for line in text.splitlines():
            m = ARP_RE_LINUX.search(line)
            if m:
                table[m.group("ip")] = m.group("mac").lower()
        return table

    try:
        text = subprocess.check_output(["arp", "-a"], text=True, timeout=5)
    except (OSError, subprocess.CalledProcessError, subprocess.TimeoutExpired):
        return table

    for line in text.splitlines():
        m = ARP_RE_MACOS.search(line)
        if m:
            table[m.group("ip")] = m.group("mac").lower()
    return table


def discover_hosts(
    network: ipaddress.IPv4Network,
    *,
    workers: int = 64,
    timeout_sec: float = 0.35,
    include_all: bool = False,
) -> list[LanHost]:
    alive = ping_sweep(network, workers=workers, timeout_sec=timeout_sec)
    arp = read_arp_table()

    discovered: list[LanHost] = []
    seen: set[str] = set()

    for ip in sorted(alive, key=ipaddress.IPv4Address):
        host = LanHost(ip=ip, mac=arp.get(ip))
        seen.add(ip)
        if include_all or host.is_apple:
            discovered.append(host)

    # Sleeping Mac may not answer ping; still try ARP entries inside subnet.
    for ip, mac in arp.items():
        try:
            if ipaddress.IPv4Address(ip) not in network:
                continue
        except ValueError:
            continue
        if ip in seen:
            continue
        host = LanHost(ip=ip, mac=mac)
        if include_all or host.is_apple:
            discovered.append(host)

    return discovered


def send_magic_packet(mac: str) -> None:
    parts = mac.lower().split(":")
    if len(parts) != 6:
        return
    try:
        mac_bytes = bytes(int(p, 16) for p in parts)
    except ValueError:
        return

    payload = b"\xff" * 6 + mac_bytes * 16
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        sock.sendto(payload, ("255.255.255.255", 9))
        sock.sendto(payload, ("255.255.255.255", 7))
    finally:
        sock.close()


def nudge_host(ip: str, mac: str | None = None) -> None:
    """Send traffic that can wake a sleeping Mac with 'Wake for network access' enabled."""
    if mac:
        send_magic_packet(mac)

    for port in WAKE_PORTS:
        sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        try:
            sock.settimeout(0.25)
            sock.connect_ex((ip, port))
        except OSError:
            pass
        finally:
            sock.close()

    _ping_once(ip, timeout_sec=0.5)
    _ping_once(ip, timeout_sec=0.5)


def wake_hosts(hosts: Iterable[LanHost]) -> list[str]:
    woken: list[str] = []
    for host in hosts:
        nudge_host(host.ip, host.mac)
        woken.append(host.ip)
    return woken


def wake_lan(
    *,
    subnet: str | None = None,
    target_ip: str | None = None,
    wake_all: bool = False,
    workers: int = 64,
    ping_timeout_sec: float = 0.35,
) -> WakeReport:
    network = detect_local_network(subnet)

    if target_ip:
        arp = read_arp_table()
        hosts = [LanHost(ip=target_ip, mac=arp.get(target_ip))]
        woken = wake_hosts(hosts)
        return WakeReport(scanned=1, candidates=hosts, woken=woken)

    hosts = discover_hosts(
        network,
        workers=workers,
        timeout_sec=ping_timeout_sec,
        include_all=wake_all,
    )
    woken = wake_hosts(hosts)
    return WakeReport(
        scanned=network.num_addresses,
        candidates=hosts,
        woken=woken,
    )
