"""Print receiver lines in the frozen JSON format.

One telemetry line per node every interval (default 30 s). A door opening is
its own line. --fault warm holds the temperature above temp_max. --fault door
holds the door open.

Run from the repository root:

  python simulator/serial_sim.py
  python simulator/serial_sim.py --fault warm
  python simulator/serial_sim.py --fault door
"""

import argparse
import json
import time

NODES = (
    {
        "node_id": 1,
        "temperature": 4.2,
        "humidity": 61.5,
        "temp_max": 5.0,
        "rssi": -58,
        "fw_build": 3,
        "start_seq": 1042,
    },
    {
        "node_id": 2,
        "temperature": -18.2,
        "humidity": 70.0,
        "temp_max": -15.0,
        "rssi": -64,
        "fw_build": 3,
        "start_seq": 880,
    },
)


def build_sample(node, seq, fault, tick):
    """Build one telemetry object for this node, fault mode, and sample index."""
    temperature = node["temperature"]
    if fault == "warm":
        temperature = round(node["temp_max"] + 2.0, 1)
    door_open = True if fault == "door" else tick % 4 == 1
    return {
        "node_id": node["node_id"],
        "type": "telemetry",
        "temperature": temperature,
        "humidity": node["humidity"],
        "door_open": door_open,
        "sensor_ok": True,
        "seq": seq,
        "rssi": node["rssi"],
        "temp_max": node["temp_max"],
        "fw_build": node["fw_build"],
    }


def main():
    parser = argparse.ArgumentParser(description="Stream simulated receiver lines")
    parser.add_argument(
        "--interval",
        type=float,
        default=30,
        help="Seconds between samples for both nodes (default 30)",
    )
    parser.add_argument(
        "--fault",
        choices=("none", "warm", "door"),
        default="none",
        help="warm keeps the sensor above temp_max; door keeps the door open",
    )
    args = parser.parse_args()
    if args.interval < 0:
        parser.error("--interval must be >= 0")

    seq = {node["node_id"]: node["start_seq"] for node in NODES}
    tick = 0
    try:
        while True:
            for node in NODES:
                sample = build_sample(node, seq[node["node_id"]], args.fault, tick)
                seq[node["node_id"]] += 1
                print(json.dumps(sample, separators=(",", ":")), flush=True)
            tick += 1
            time.sleep(args.interval)
    except KeyboardInterrupt:
        return


if __name__ == "__main__":
    main()
