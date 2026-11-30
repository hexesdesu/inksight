"""Verify the checked-in firmware against manifest.json; does not access hardware."""
import hashlib
import json
from pathlib import Path

root = Path(__file__).resolve().parents[1]
manifest = json.loads((root / "manifest.json").read_text(encoding="utf-8"))
for name, expected in manifest["files"].items():
    path = root / "bin" / name
    data = path.read_bytes()
    if len(data) != expected["size"] or hashlib.sha256(data).hexdigest() != expected["sha256"]:
        raise SystemExit(f"Release integrity check failed: {name}")
    print(f"PASS: {name} ({len(data)} bytes)")
