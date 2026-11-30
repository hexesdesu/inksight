"""Runs the bench endpoints on loopback and checks fixtures with the actual C++ decoder.
Usage: python tests/test_mock_backend.py --decoder <compiled image_codec_test executable>
"""
import argparse
import http.client
import importlib.util
import json
from pathlib import Path
import subprocess
import tempfile
import threading
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("mock_backend", ROOT / "tools/mock_backend.py")
mock = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mock)
DECODER = None


class BenchTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.server = mock.BenchServer(("127.0.0.1", 0), mock.Handler)
        cls.thread = threading.Thread(target=cls.server.serve_forever, daemon=True)
        cls.thread.start()

    @classmethod
    def tearDownClass(cls):
        cls.server.shutdown()
        cls.server.server_close()
        cls.thread.join()

    def request(self, method, path, body=None):
        conn = http.client.HTTPConnection("127.0.0.1", self.server.server_port, timeout=5)
        conn.request(method, path, body, {"Content-Type": "application/json"})
        response = conn.getresponse()
        return conn, response

    def test_1_pairing(self):
        conn, res = self.request("POST", "/api/device/00:11:22:33:44:55/token", "{}")
        self.assertEqual(json.loads(res.read())["token"], "bench-token-8266")
        conn.close()
        conn, res = self.request("POST", "/api/device/00:11:22:33:44:55/claim-token", '{"pair_code":"839201"}')
        self.assertEqual(json.loads(res.read())["pair_code"], "839201")
        conn.close()
        conn, res = self.request("POST", "/api/device/00:11:22:33:44:55/runtime", '{"mode":"active"}')
        self.assertEqual(json.loads(res.read()), {"ok": True, "runtime_mode": "active"})
        conn.close()
        conn, res = self.request("GET", "/api/device/00:11:22:33:44:55/state")
        self.assertEqual(json.loads(res.read())["runtime_mode"], "active")
        conn.close()
        conn, res = self.request("POST", "/api/device/00:11:22:33:44:55/runtime", '{"mode":"invalid"}')
        self.assertEqual(res.status, 400)
        res.read(); conn.close()

    def test_2_images_and_chunked_transport(self):
        with tempfile.TemporaryDirectory() as folder:
            for mode in ("raw", "bmp", "chunked"):
                self.server.mode = mode
                conn, res = self.request("GET", "/api/render?w=400&h=300&colors=3&bpp=2")
                data = res.read()
                self.assertEqual(res.status, 200)
                self.assertEqual(data, mock.bmp_image() if mode == "bmp" else mock.raw_image())
                target = Path(folder) / (mode + ".img")
                target.write_bytes(data)
                subprocess.run([DECODER, str(target)], check=True)
                conn.close()

    def test_3_truncated_image(self):
        self.server.mode = "truncated"
        conn, res = self.request("GET", "/api/render")
        with self.assertRaises(http.client.IncompleteRead):
            res.read()
        conn.close()

    def test_4_wrong_content_type_and_size(self):
        self.server.mode = "html"
        conn, res = self.request("GET", "/api/render")
        self.assertEqual(res.getheader("Content-Type"), "text/html")
        res.read()
        conn.close()
        self.server.mode = "oversize"
        conn, res = self.request("GET", "/api/render")
        self.assertEqual(int(res.getheader("Content-Length")), 400001)
        conn.close()

    def test_5_remote_refresh(self):
        conn, res = self.request("GET", "/mock/mode?value=raw")
        res.read(); conn.close()
        conn, res = self.request("GET", "/api/device/00:11:22:33:44:55/state")
        self.assertEqual(json.loads(res.read())["pending_refresh"], 1)
        conn.close()
        conn, res = self.request("GET", "/api/render")
        res.read(); conn.close()
        self.assertFalse(self.server.pending)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--decoder", required=True)
    args, remaining = parser.parse_known_args()
    DECODER = str(Path(args.decoder).resolve())
    unittest.main(argv=[__file__] + remaining)
