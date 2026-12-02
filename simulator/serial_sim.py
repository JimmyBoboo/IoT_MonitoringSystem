"""Print a few example receiver lines in the frozen JSON format.

This does not simulate packet loss, buffering, alarms, or CoreIOT.
Run from the repository root: python simulator/serial_sim.py
"""

import json


SAMPLES = (
    {
        "node_id": 1,
        "type": "telemetry",
        "temperature": 4.2,
        "humidity": 61.5,
        "door_open": False,
        "sensor_ok": True,
        "seq": 1042,
        "rssi": -58,
        "temp_max": 5.0,
        "fw_build": 3,
    },
    {
        "node_id": 2,
        "type": "telemetry",
        "temperature": -18.2,
        "humidity": 70.0,
        "door_open": False,
        "sensor_ok": True,
        "seq": 880,
        "rssi": -64,
        "temp_max": -15.0,
        "fw_build": 3,
    },
    {
        "node_id": 1,
        "type": "telemetry",
        "temperature": 6.4,
        "humidity": 58.0,
        "door_open": True,
        "sensor_ok": True,
        "seq": 1043,
        "rssi": -57,
        "temp_max": 5.0,
        "fw_build": 3,
    },
)


def main():
    for sample in SAMPLES:
        print(json.dumps(sample, separators=(",", ":")))


if __name__ == "__main__":
    main()
