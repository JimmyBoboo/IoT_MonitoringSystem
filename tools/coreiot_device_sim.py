#!/usr/bin/env python3
"""Lab 1 style test device for the Cold Unit rule chain (Member A, T12/T13).

Publishes cold-unit telemetry for ONE CoreIOT device straight over MQTT
(v1/devices/me/telemetry), so RuleChain, alarms and Telegram can be built and timed
before the nodes, receiver and gateway are finished. Use a test device such as
"fridge-test" with device profile "cold-unit" and the attributes from
docs/coreiot/rulechain-and-alerts.md.

Scenarios:
  normal     6 normal readings, 5 s apart
  high_temp  temperature above temp_max long enough to raise HighTemperature, then back
  door       door open longer than door_max_s, then closed
  sync       sends client attribute temp_max_req and times the shared temp_max coming back
  offline    one reading, then silence (NodeOffline after inactivityTimeout), then resume
  all        normal, high_temp, door, sync

Examples:
  pip install "paho-mqtt>=2.0"
  python coreiot_device_sim.py --token <device token> --scenario high_temp
  python coreiot_device_sim.py --scenario door --dry-run          # print, do not send
"""

import argparse
import json
import random
import sys
import threading
import time
from datetime import datetime


def stamp():
    return datetime.now().strftime("%H:%M:%S.%f")[:-3]


def log(text):
    print(f"[{stamp()}] {text}", flush=True)


class Device:
    def __init__(self, args):
        self.args = args
        self.client = None
        self.seq = 0
        self.attr_event = threading.Event()
        self.last_attr = {}
        if args.dry_run:
            return
        try:
            import paho.mqtt.client as mqtt
        except ImportError:
            sys.exit('paho-mqtt is missing: pip install "paho-mqtt>=2.0"')
        self.client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=f"cold-sim-{random.randint(0, 99999)}")
        self.client.username_pw_set(args.token)
        self.client.on_connect = self._on_connect
        self.client.on_message = self._on_message
        self.client.connect(args.host, args.port, keepalive=60)
        self.client.loop_start()
        time.sleep(1.5)

    def _on_connect(self, client, userdata, flags, reason_code, properties):
        if reason_code == 0:
            log(f"connected to {self.args.host}:{self.args.port}")
            client.subscribe("v1/devices/me/attributes")
        else:
            log(f"connection refused: {reason_code} (check the token)")

    def _on_message(self, client, userdata, msg):
        try:
            data = json.loads(msg.payload)
        except json.JSONDecodeError:
            return
        log(f"shared attribute update: {data}")
        self.last_attr = data
        self.attr_event.set()

    def publish(self, topic, payload):
        text = json.dumps(payload)
        if self.client is None:
            log(f"(dry run) {topic} {text}")
            return
        self.client.publish(topic, text, qos=1)
        log(f"sent {text}")

    def telemetry(self, temperature, door_open=False, sensor_ok=True):
        self.seq += 1
        self.publish("v1/devices/me/telemetry", {
            "temperature": temperature, "humidity": round(random.uniform(55, 65), 1),
            "door_open": door_open, "sensor_ok": sensor_ok, "seq": self.seq, "rssi": -55,
        })

    def close(self):
        if self.client is not None:
            self.client.loop_stop()
            self.client.disconnect()


def every(period, count, fn):
    for i in range(count):
        fn(i)
        if i < count - 1:
            time.sleep(period)


def normal(dev, a):
    log("scenario normal")
    every(a.period, 6, lambda i: dev.telemetry(round(a.normal_temp + random.uniform(-0.3, 0.3), 1)))


def high_temp(dev, a):
    log(f"scenario high_temp: {a.high_temp} C for {a.breach_s} s (temp_max {a.temp_max}, delay {a.delay_s} s)")
    every(a.period, 2, lambda i: dev.telemetry(a.normal_temp))
    time.sleep(a.period)
    log(">>> BREACH STARTS NOW: expect HighTemperature about delay_s from here")
    steps = max(1, int(a.breach_s / a.period) + 1)
    every(a.period, steps, lambda i: dev.telemetry(a.high_temp))
    time.sleep(a.period)
    log(">>> BACK TO NORMAL: expect CLEARED")
    every(a.period, 3, lambda i: dev.telemetry(a.normal_temp))


def door(dev, a):
    log(f"scenario door: open for {a.door_open_s} s (door_max {a.door_max_s} s)")
    dev.telemetry(a.normal_temp, door_open=False)
    time.sleep(a.period)
    log(">>> DOOR OPENS NOW: expect DoorOpen about door_max_s from here")
    steps = max(1, int(a.door_open_s / a.period) + 1)
    every(a.period, steps, lambda i: dev.telemetry(a.normal_temp, door_open=True))
    time.sleep(a.period)
    log(">>> DOOR CLOSED: expect CLEARED")
    every(a.period, 2, lambda i: dev.telemetry(a.normal_temp, door_open=False))


def sync(dev, a):
    log(f"scenario sync: temp_max_req {a.temp_max_req}")
    dev.attr_event.clear()
    t0 = time.monotonic()
    dev.publish("v1/devices/me/attributes", {"temp_max_req": a.temp_max_req})
    if dev.client is None:
        return
    if dev.attr_event.wait(15):
        ms = (time.monotonic() - t0) * 1000
        log(f">>> shared temp_max came back after {ms:.0f} ms: {dev.last_attr}")
    else:
        log(">>> no shared attribute update within 15 s: check the sync branch and its debug output")
    time.sleep(1)
    log(f"restoring temp_max {a.temp_max}")
    dev.publish("v1/devices/me/attributes", {"temp_max_req": a.temp_max})
    time.sleep(3)


def offline(dev, a):
    log(f"scenario offline: silent for {a.offline_s} s (inactivityTimeout should be 90000 ms)")
    dev.telemetry(a.normal_temp)
    t0 = time.monotonic()
    while time.monotonic() - t0 < a.offline_s:
        time.sleep(10)
        log(f"silent for {time.monotonic() - t0:.0f} s")
    log(">>> sending again: expect NodeOffline CLEARED")
    dev.telemetry(a.normal_temp)
    time.sleep(3)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--host", default="app.coreiot.io")
    ap.add_argument("--port", type=int, default=1883)
    ap.add_argument("--token", default="")
    ap.add_argument("--scenario", default="all",
                    choices=["normal", "high_temp", "door", "sync", "offline", "all"])
    ap.add_argument("--period", type=float, default=5.0, help="seconds between readings (node fast period)")
    ap.add_argument("--normal-temp", type=float, default=4.0)
    ap.add_argument("--high-temp", type=float, default=7.5)
    ap.add_argument("--temp-max", type=float, default=5.0)
    ap.add_argument("--delay-s", type=float, default=15.0)
    ap.add_argument("--breach-s", type=float, default=30.0)
    ap.add_argument("--door-max-s", type=float, default=20.0)
    ap.add_argument("--door-open-s", type=float, default=30.0)
    ap.add_argument("--temp-max-req", type=float, default=4.0)
    ap.add_argument("--offline-s", type=float, default=150.0)
    ap.add_argument("--dry-run", action="store_true", help="print payloads, do not connect")
    a = ap.parse_args()
    if not a.dry_run and not a.token:
        ap.error("--token is required unless --dry-run")
    dev = Device(a)
    plan = {"normal": [normal], "high_temp": [high_temp], "door": [door], "sync": [sync],
            "offline": [offline], "all": [normal, high_temp, door, sync]}[a.scenario]
    try:
        for step in plan:
            step(dev, a)
    finally:
        dev.close()


if __name__ == "__main__":
    main()
