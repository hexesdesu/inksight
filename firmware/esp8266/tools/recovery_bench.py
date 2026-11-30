"""Physical serial fault tests; wifi/stall scenarios deliberately interrupt service.

Usage: python tools/recovery_bench.py wifi --port COM5 --seconds 130 --log wifi.log
       python tools/recovery_bench.py stall --port COM5 --seconds 270 --log stall.log
"""
import argparse
import re
import sys
import time
from pathlib import Path

import serial

sys.stdout.reconfigure(encoding="utf-8")
parser = argparse.ArgumentParser()
parser.add_argument("scenario", choices=["observe", "wifi", "stall", "scheduled"])
parser.add_argument("--port", required=True)
parser.add_argument("--seconds", type=float, default=100)
parser.add_argument("--log", required=True)
args = parser.parse_args()
port = serial.Serial()
port.port = args.port
port.baudrate = 115200
port.timeout = .1
port.dtr = False
port.rts = False
port.open()
start = time.monotonic()
pending = bytearray()
lines = []
sent_fault = False
sent_final = False
port.write(b"i\n")
with Path(args.log).open("w", encoding="utf-8") as log:
    while time.monotonic() - start < args.seconds:
        elapsed = time.monotonic() - start
        if not sent_fault and elapsed >= 3:
            if args.scenario == "wifi":
                port.write(b"z wifi-off\n")
            elif args.scenario == "stall":
                port.write(b"z stall\n")
            sent_fault = True
        if not sent_final and elapsed >= args.seconds - 10:
            port.write(b"i\n")
            sent_final = True
        pending.extend(port.read(4096))
        while b"\n" in pending:
            raw, _, pending = pending.partition(b"\n")
            text = raw.decode("utf-8", "replace").rstrip("\r")
            text = re.sub(r"\[WIFI\] Connecting to .*", "[WIFI] Connecting to <configured network>", text)
            lines.append(text)
            entry = f"{elapsed:7.1f}s {text}"
            log.write(entry + "\n")
            log.flush()
            print(entry, flush=True)
port.close()
text = "\n".join(lines)
if args.scenario == "wifi":
    assert "[FAULT] Wi-Fi radio off" in text
    assert "[WIFI] Retry 2" in text
    restored = text.split("[FAULT] Wi-Fi outage ended;", 1)[1]
    assert "[RUNTIME] Report active OK" in restored
    assert "[IMAGE]" in restored
    assert "[STATE] runtime=active online=1" in restored
    assert "portal=0 paused=0 backend=1" in restored
    assert "Captive portal started" not in text
elif args.scenario == "stall":
    assert "[FAULT] Yielding stall" in text
    restored = text.split("[RECOVERY] Previous application stall: phase=test-stall", 1)[1]
    elapsed_ms = int(re.search(r"elapsed=(\d+) ms", restored).group(1))
    assert 180000 <= elapsed_ms <= 182000, elapsed_ms
    assert "[RUNTIME] Report active OK" in restored
    assert "[EPD] File full refresh OK" in restored
    assert "[STATE] runtime=active online=1" in restored
    assert "portal=0 paused=0 backend=1" in restored
elif args.scenario == "scheduled":
    remaining = int(re.search(r"refresh_in=(\d+) s", text).group(1))
    downloads = re.findall(r"^\s*([\d.]+)s \[IMAGE\] Downloaded",
                           Path(args.log).read_text(encoding="utf-8"), re.MULTILINE)
    assert remaining > 0 and downloads
    assert float(downloads[0]) >= remaining
    assert "[FAULT]" not in text and "[BOOT]" not in text
    assert "[EPD] File full refresh OK" in text or "[IMAGE] Unchanged; skip refresh" in text
    assert "portal=0 paused=0 backend=1" in text
print("BENCH PASS:", args.scenario, flush=True)
