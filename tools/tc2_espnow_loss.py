#!/usr/bin/env python3
"""TC2: ESP-NOW delivery rate and RSSI from a node burst (Member A, T06).

The node sends a burst of N telemetry packets with consecutive seq numbers and NO retries
(hold BOOT 3 s, or type "burst 500 100" in its serial console). This tool reads the
receiver output, finds the burst, and reports packets received / sent and RSSI.
Pass criterion (spec TC2): delivery >= 95 % at 10 m.

Live, receiver on USB (stop the gateway first):
  python tc2_espnow_loss.py --port COM5 --node 1 --label "10 m, door closed"
From a file written by serial_logger.py (or raw receiver lines):
  python tc2_espnow_loss.py --log logs/receiver_x.jsonl --node 1 --label "5 m"
Each run appends one row to tc2_results.csv for the report.
"""

import argparse
import csv
import json
import statistics
import sys
import time
from datetime import datetime
from pathlib import Path

BURST_GAP_S = 2.0  # a pause longer than this ends a burst


def parse(line, now_s):
    line = line.strip()
    if not line.startswith("{"):
        return None
    try:
        obj = json.loads(line)
    except json.JSONDecodeError:
        return None
    if obj.get("type") != "telemetry":
        return None
    t = obj.get("host_ts_ms")
    obj["_t"] = t / 1000.0 if t is not None else now_s
    return obj


def bursts(packets):
    """Split packets (sorted by time) into groups separated by quiet gaps."""
    groups, current = [], []
    for p in packets:
        if current and p["_t"] - current[-1]["_t"] > BURST_GAP_S:
            groups.append(current)
            current = []
        current.append(p)
    if current:
        groups.append(current)
    return groups


def analyse(packets, expect, first_seq=None):
    seqs = sorted({p["seq"] for p in packets})
    if first_seq is not None:
        seqs = [q for q in seqs if first_seq <= q < first_seq + expect]
    rssi = [p["rssi"] for p in packets if isinstance(p.get("rssi"), int) and p["rssi"] != 0]
    span = seqs[-1] - seqs[0] + 1 if seqs else 0
    sent = max(expect, span)
    start = first_seq if first_seq is not None else (seqs[0] if seqs else 0)
    if first_seq is not None:
        sent = expect
    missing = sorted(set(range(start, start + sent)) - set(seqs)) if seqs else []
    return {
        "received": len(seqs),
        "sent": sent,
        "delivery_pct": round(100.0 * len(seqs) / sent, 2) if sent else 0.0,
        "first_seq": seqs[0] if seqs else None,
        "last_seq": seqs[-1] if seqs else None,
        "duration_s": round(packets[-1]["_t"] - packets[0]["_t"], 1) if packets else 0,
        "rssi_mean": round(statistics.mean(rssi), 1) if rssi else None,
        "rssi_min": min(rssi) if rssi else None,
        "rssi_max": max(rssi) if rssi else None,
        "missing_first": missing[:20],
    }


def from_log(path, node):
    packets = []
    with open(path, encoding="utf-8") as f:
        for i, line in enumerate(f):
            p = parse(line, i * 0.1)
            if p and p.get("node_id") == node:
                packets.append(p)
    return packets


def from_port(port_name, node, idle_s):
    try:
        import serial
    except ImportError:
        sys.exit("pyserial is missing: pip install pyserial")
    packets = []
    print("waiting for the burst (hold BOOT 3 s on the node, or type: burst 500 100)")
    with serial.Serial(port_name, 115200, timeout=0.5) as port:
        while True:
            raw = port.readline().decode("utf-8", errors="replace")
            now = time.time()
            p = parse(raw, now)
            if p and p.get("node_id") == node:
                packets.append(p)
                if len(packets) % 50 == 0:
                    print(f"  {len(packets)} packets")
            if len(packets) > 20 and now - packets[-1]["_t"] > idle_s:
                return packets


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    src = ap.add_mutually_exclusive_group(required=True)
    src.add_argument("--port")
    src.add_argument("--log")
    ap.add_argument("--node", type=int, default=1)
    ap.add_argument("--expect", type=int, default=500, help="packets in the burst")
    ap.add_argument("--label", default="", help='e.g. "10 m, through fridge door"')
    ap.add_argument("--idle", type=float, default=5.0)
    ap.add_argument("--first-seq", type=int, default=None,
                    help="first seq of the burst, as printed by the node ([tc2] done: seq A..B)")
    ap.add_argument("--results", default="tc2_results.csv")
    a = ap.parse_args()

    packets = from_port(a.port, a.node, a.idle) if a.port else from_log(a.log, a.node)
    groups = [g for g in bursts(packets) if len(g) >= 20]
    if not groups:
        sys.exit("no burst found (need at least 20 telemetry packets close together)")
    burst = max(groups, key=len)
    r = analyse(burst, a.expect, a.first_seq)
    verdict = "PASS" if r["delivery_pct"] >= 95.0 else "FAIL"
    print(f"\nTC2 node {a.node} {a.label}: {r['received']}/{r['sent']} = {r['delivery_pct']} % -> {verdict}")
    print(f"seq {r['first_seq']}..{r['last_seq']}, {r['duration_s']} s, "
          f"RSSI mean {r['rssi_mean']} dBm (min {r['rssi_min']}, max {r['rssi_max']})")
    if r["missing_first"]:
        print(f"first missing seq: {r['missing_first']}")
    new = not Path(a.results).exists()
    with open(a.results, "a", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        if new:
            w.writerow(["time", "node", "label", "received", "sent", "delivery_pct", "verdict",
                        "rssi_mean", "rssi_min", "rssi_max", "duration_s"])
        w.writerow([datetime.now().isoformat(timespec="seconds"), a.node, a.label, r["received"], r["sent"],
                    r["delivery_pct"], verdict, r["rssi_mean"], r["rssi_min"], r["rssi_max"], r["duration_s"]])
    print(f"appended to {a.results}")


if __name__ == "__main__":
    main()
