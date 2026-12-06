"""Confirm the CoreIOT gateway topics with one device and one telemetry point.

Copy gateway/.env.example to gateway/.env and set GATEWAY_TOKEN first.
Run from the repository root:

  python -m gateway.probe_coreiot
"""

import os
import sys
import time
from pathlib import Path

from dotenv import load_dotenv

from gateway import coreiot_client


def main():
    load_dotenv(Path(__file__).resolve().parent / ".env")
    token = os.environ.get("GATEWAY_TOKEN", "")
    if not token or token == "replace-me":
        print(
            "Set GATEWAY_TOKEN in gateway/.env to the CoreIOT gateway device token.",
            file=sys.stderr,
        )
        return 1

    client = coreiot_client.connect()
    try:
        coreiot_client.publish_connect("fridge-1")
        print("published v1/gateway/connect fridge-1", flush=True)
        coreiot_client.publish_telemetry(
            "fridge-1",
            {
                "temperature": 4.2,
                "humidity": 61.5,
                "door_open": False,
                "sensor_ok": True,
                "rssi": -58,
                "seq": 1,
            },
            timestamp_ms=int(time.time() * 1000),
        )
        print("published v1/gateway/telemetry fridge-1", flush=True)
        time.sleep(2)
        print("probe finished; check that fridge-1 appears in CoreIOT", flush=True)
        return 0
    finally:
        client.disconnect()
        client.loop_stop()


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Exception as exc:
        print(f"probe failed: {exc}", file=sys.stderr)
        raise SystemExit(1)
