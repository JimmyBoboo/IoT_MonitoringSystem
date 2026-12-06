#!/usr/bin/env python3
"""Log the receiver's USB serial lines with PC timestamps (Member A: 24-hour run, TC3/TC4/TC9).

Every JSON line from the receiver is written to a JSONL file with "host_ts_ms" and
"host_time" added, so the 24-hour run doubles as T09 training data even before the
gateway's own storage works. Non-JSON lines are kept under {"raw": ...}.
Only one program can own the serial port: stop the gateway while this runs, or let the
gateway log instead once its SQLite buffer works.

  pip install pyserial
  python serial_logger.py --port COM5                 # Windows
  python serial_logger.py --port /dev/ttyACM0 --out logs/run_24h.jsonl
"""

import argparse
import json
import sys
import time
from datetime import datetime
from pathlib import Path


def annotate(line, now_ms):
    line = line.strip()
    if not line:
        return None
    try:
        obj = json.loads(line)
        if not isinstance(obj, dict):
            obj = {"raw": line}
    except json.JSONDecodeError:
        obj = {"raw": line}
    obj["host_ts_ms"] = now_ms
    obj["host_time"] = datetime.fromtimestamp(now_ms / 1000).isoformat(timespec="milliseconds")
    return obj


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", required=True)
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--out", default=None, help="default logs/receiver_<date>.jsonl")
    ap.add_argument("--quiet", action="store_true", help="do not echo lines")
    a = ap.parse_args()
    try:
        import serial
    except ImportError:
        sys.exit("pyserial is missing: pip install pyserial")
    out = Path(a.out or f"logs/receiver_{datetime.now():%Y%m%d_%H%M%S}.jsonl")
    out.parent.mkdir(parents=True, exist_ok=True)
    counts = {}
    print(f"logging {a.port} to {out} (Ctrl+C to stop)")
    with serial.Serial(a.port, a.baud, timeout=1) as port, out.open("a", encoding="utf-8") as f:
        try:
            while True:
                raw = port.readline()
                if not raw:
                    continue
                obj = annotate(raw.decode("utf-8", errors="replace"), int(time.time() * 1000))
                if obj is None:
                    continue
                f.write(json.dumps(obj, separators=(",", ":")) + "\n")
                f.flush()
                key = obj.get("type", "raw")
                counts[key] = counts.get(key, 0) + 1
                if not a.quiet:
                    print(obj.get("host_time"), raw.decode("utf-8", errors="replace").strip())
        except KeyboardInterrupt:
            pass
    print("lines by type:", counts)


if __name__ == "__main__":
    main()
