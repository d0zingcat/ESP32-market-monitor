#!/usr/bin/env python3
import argparse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import urllib.request


class Relay(BaseHTTPRequestHandler):
    upstream = ""
    proxy = ""

    def do_GET(self):
        if not self.path.startswith("/api/market"):
            self.send_error(404)
            return

        url = self.upstream + self.path
        opener = urllib.request.build_opener(
            urllib.request.ProxyHandler({"http": self.proxy, "https": self.proxy})
        )
        req = urllib.request.Request(url, headers={"User-Agent": "rlcd-proxy-relay/0.1"})
        try:
            with opener.open(req, timeout=15) as resp:
                body = resp.read()
                self.send_response(resp.status)
                self.send_header("Content-Type", resp.headers.get("Content-Type", "application/json"))
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
        except Exception as exc:
            body = ('{"error":"proxy relay failed","detail":"%s"}' % str(exc).replace('"', "'")).encode()
            self.send_response(502)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

    def log_message(self, fmt, *args):
        print("%s - %s" % (self.address_string(), fmt % args), flush=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--host", default="0.0.0.0")
    parser.add_argument("--port", type=int, default=7788)
    parser.add_argument("--proxy", default="http://127.0.0.1:7890")
    parser.add_argument("--upstream", default="http://rlcd-market-monitor.d0zingcat.workers.dev")
    args = parser.parse_args()

    Relay.upstream = args.upstream.rstrip("/")
    Relay.proxy = args.proxy
    server = ThreadingHTTPServer((args.host, args.port), Relay)
    print(f"relay listening on {args.host}:{args.port}, proxy={args.proxy}", flush=True)
    server.serve_forever()


if __name__ == "__main__":
    main()
