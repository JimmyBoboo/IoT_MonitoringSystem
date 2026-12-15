"""T09 training and TC10 evaluation.

Follows the CRISP cycle from Chou's Learning Lifecycle: data preparation, modeling,
evaluation. Deployment is anomaly.score_window() in the running gateway.

  python -m gateway.train_anomaly fridge-1              train on all logged data and save
  python -m gateway.train_anomaly fridge-1 --evaluate   TC10: train on the first 70 %,
                                                        inject faults into the rest and
                                                        compare with the z-score baseline
"""

import argparse
import random
from datetime import datetime

from gateway import anomaly, buffer, serial_reader
from gateway.app import DEFAULT_DB, DEFAULT_NODES

# minutes of fault, then minutes to recover
FAULTS = {
    "unplugged": (20, 15),  # fridge unplugged for 20 min
    "door_ajar": (15, 10),
    "sensor_warmed": (8, 3),
}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("device_name")
    parser.add_argument("--db", default=str(DEFAULT_DB))
    parser.add_argument("--evaluate", action="store_true")
    parser.add_argument("--faults", type=int, default=10, help="faults of each type")
    parser.add_argument("--since", help='only use data from this local time, e.g. "2026-12-15 18:45"')
    args = parser.parse_args()

    nodes = serial_reader.load_nodes(DEFAULT_NODES)
    node_id = next((nid for nid, info in nodes.items() if info["device_name"] == args.device_name), None)
    if node_id is None:
        raise SystemExit(f"{args.device_name} is not in nodes.yaml")

    buffer.open_db(args.db)
    # skip start-up and test sessions: the model should only learn normal running
    since_ms = 0
    if args.since:
        since_ms = datetime.strptime(args.since, "%Y-%m-%d %H:%M").timestamp() * 1000
    rows = buffer.readings_for(node_id, since_ms)
    # count logged time only, not the gaps between sessions
    hours = sum(min(b[0] - a[0], 60) for a, b in zip(rows, rows[1:])) / 3600
    print(f"{len(rows)} readings, {hours:.1f} hours")
    if hours < 2:
        raise SystemExit("need at least a couple of hours of normal data")

    if not args.evaluate:
        # data preparation and modeling
        windows = [w for _, w in anomaly.make_windows(rows)]
        anomaly.fit(args.device_name, windows)
        anomaly.save(args.device_name)
        print(f"model saved to {anomaly.MODEL_DIR / (args.device_name + '.joblib')}")
        return

    evaluate(args.device_name, rows, args.faults)


# Evaluation step: compare with the z-score baseline before trusting the model.
def evaluate(name, rows, faults_per_type):
    split = rows[int(len(rows) * 0.7)][0]
    train = [r for r in rows if r[0] < split]
    test = [r for r in rows if r[0] >= split]
    anomaly.fit(name, [w for _, w in anomaly.make_windows(train)])

    # false alarms: the untouched test data is all normal
    windows = anomaly.make_windows(test, step_s=anomaly.WINDOW_S)
    days = len(windows) * anomaly.WINDOW_S / 86400
    ai_false = sum(1 for _, w in windows if _ai_flag(name, w))
    z_false = sum(1 for _, w in windows if anomaly.zscore_flag(name, w))

    print(f"\ntest data: {len(windows)} windows ({days:.2f} days)")
    print(f"{'fault':<15}{'AI detected':>12}{'z-score detected':>18}")
    random.seed(1)
    for kind, (minutes, recover) in FAULTS.items():
        ai_hits = z_hits = 0
        for _ in range(faults_per_type):
            start = random.uniform(test[0][0], test[-1][0] - (minutes + recover + 10) * 60)
            faulty = inject(test, kind, start, minutes, recover)
            hit = [w for s, w in anomaly.make_windows(faulty, step_s=anomaly.WINDOW_S)
                   if s + anomaly.WINDOW_S > start and s < start + (minutes + recover) * 60]
            ai_hits += any(_ai_flag(name, w) for w in hit)
            z_hits += any(anomaly.zscore_flag(name, w) for w in hit)
        print(f"{kind:<15}{ai_hits:>8}/{faults_per_type}{z_hits:>14}/{faults_per_type}")
    print(f"{'false alarms/day':<15}{ai_false / days:>12.1f}{z_false / days:>18.1f}")


def _ai_flag(name, window):
    result = anomaly.score_window(name, window)
    return result is not None and result[1] is not None


def inject(rows, kind, start, minutes, recover):
    """Copy of rows with one fault added."""
    end = start + minutes * 60
    back = end + recover * 60
    out = []
    for ts, temp, door in rows:
        if start <= ts < back and temp is not None:
            if ts < end:
                minutes_in = (ts - start) / 60
            else:
                minutes_in = minutes * (back - ts) / (back - end)
            if kind == "unplugged":
                temp += 0.15 * minutes_in
            elif kind == "door_ajar":
                temp += 0.05 * minutes_in
            elif kind == "sensor_warmed" and ts < end:
                temp += 2.5
        if kind == "door_ajar" and start <= ts < end:
            door = True
        out.append((ts, temp, door))
    return out


if __name__ == "__main__":
    main()
