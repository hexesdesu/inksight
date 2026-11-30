"""Local bench backend. No AI services, account, or third-party Python packages.

Run: python tools/mock_backend.py --host 0.0.0.0 --port 8080
Configure the device server as http://<computer-LAN-IP>:8080 (not localhost).
Open /mock/mode?value=raw|bmp|chunked|truncated|html|oversize in a browser.
This test server is intentionally unauthenticated; use only on a trusted LAN.
"""
import argparse
import json
import socket
import struct
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlsplit

WIDTH, HEIGHT = 400, 300
MODES = {"raw", "bmp", "chunked", "truncated", "html", "oversize"}


def raw_image():
    data = bytearray(WIDTH * HEIGHT // 4)
    for y in range(HEIGHT):
        for x in range(WIDTH):
            color = 0 if x < WIDTH // 3 else 1 if x < WIDTH * 2 // 3 else 3
            # White marker distinguishes the top-left orientation.
            if 16 <= x < 40 and 16 <= y < 40:
                color = 1
            data[y * 100 + x // 4] |= color << (6 - (x % 4) * 2)
    return bytes(data)


def bmp_image():
    # 1bpp bottom-up BMP, matching the unbound-device response shape.
    stride = (WIDTH // 8 + 3) & ~3
    pixels = bytearray(stride * HEIGHT)
    for file_y in range(HEIGHT):
        for x in range(WIDTH):
            y = HEIGHT - 1 - file_y
            white = ((x // 25 + y // 25) % 2) == 1
            if white:
                pixels[file_y * stride + x // 8] |= 128 >> (x % 8)
    offset = 62
    return (struct.pack("<2sIHHI", b"BM", offset + len(pixels), 0, 0, offset)
            + struct.pack("<IiiHHIIiiII", 40, WIDTH, HEIGHT, 1, 1, 0, len(pixels), 0, 0, 2, 0)
            + bytes((0, 0, 0, 0, 255, 255, 255, 0)) + pixels)


class BenchServer(ThreadingHTTPServer):
    daemon_threads = True
    mode = "raw"
    pending = False
    runtime_mode = "interval"


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def send_body(self, payload, content_type="application/json", status=200):
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(payload)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(payload)
        self.close_connection = True

    def send_json(self, value, status=200):
        self.send_body(json.dumps(value).encode(), status=status)

    def do_POST(self):
        length = int(self.headers.get("Content-Length", "0"))
        if length > 8192:
            self.send_json({"error": "body too large"}, 413)
            return
        try:
            data = json.loads(self.rfile.read(length) or b"{}")
        except ValueError:
            self.send_json({"error": "bad JSON"}, 400)
            return
        path = urlsplit(self.path).path
        if path.endswith("/token"):
            self.send_json({"token": "bench-token-8266", "new": False})
        elif path.endswith("/claim-token"):
            self.send_json({"ok": True, "pair_code": data.get("pair_code", "123456")})
        elif path.endswith("/runtime"):
            mode = data.get("mode", "")
            if mode not in ("active", "interval"):
                self.send_json({"error": "mode must be active or interval"}, 400)
                return
            self.server.runtime_mode = mode
            self.send_json({"ok": True, "runtime_mode": mode})
        elif path.endswith("/heartbeat") or path == "/api/config":
            self.send_json({"ok": True})
        else:
            self.send_json({"error": "not found"}, 404)

    def do_GET(self):
        parsed = urlsplit(self.path)
        if parsed.path == "/mock/mode":
            mode = parse_qs(parsed.query).get("value", ["raw"])[0]
            if mode not in MODES:
                self.send_json({"error": "invalid mode", "modes": sorted(MODES)}, 400)
                return
            self.server.mode = mode
            self.server.pending = True
            self.send_json({"mode": mode, "pending_refresh": 1})
        elif parsed.path.endswith("/state"):
            self.send_json({"pending_refresh": int(self.server.pending), "pending_mode": "", "runtime_mode": self.server.runtime_mode, "is_online": True})
        elif parsed.path == "/api/render":
            self.server.pending = False
            mode = self.server.mode
            if mode == "html":
                self.send_body(b"<html>upstream error</html>", "text/html")
                return
            if mode == "oversize":
                self.send_response(200)
                self.send_header("Content-Type", "application/octet-stream")
                self.send_header("Content-Length", "400001")
                self.send_header("Connection", "close")
                self.end_headers()
                self.close_connection = True
                return
            payload = bmp_image() if mode == "bmp" else raw_image()
            self.send_response(200)
            self.send_header("Content-Type", "image/bmp" if mode == "bmp" else "application/octet-stream")
            self.send_header("X-Refresh-Minutes", "10")
            self.send_header("Connection", "close")
            if mode == "chunked":
                self.send_header("Transfer-Encoding", "chunked")
            else:
                self.send_header("Content-Length", str(len(payload)))
            self.end_headers()
            if mode == "chunked":
                for start in range(0, len(payload), 257):
                    block = payload[start:start + 257]
                    self.wfile.write(f"{len(block):x}\r\n".encode() + block + b"\r\n")
                self.wfile.write(b"0\r\n\r\n")
            else:
                self.wfile.write(payload[:1000] if mode == "truncated" else payload)
            self.close_connection = True
        elif parsed.path == "/":
            links = " ".join(f'<a href="/mock/mode?value={mode}">{mode}</a>' for mode in sorted(MODES))
            self.send_body(("<meta charset=utf-8><h1>InkSight ESP8266 bench backend</h1>"
                            "<p>Select a response. Device polls every 30s; or send r over serial.</p>" + links).encode(),
                           "text/html; charset=utf-8")
        else:
            self.send_json({"error": "not found"}, 404)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8080)
    args = parser.parse_args()
    server = BenchServer((args.host, args.port), Handler)
    print(f"Bench backend listening on {args.host}:{server.server_port}. Ctrl+C to stop.")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
