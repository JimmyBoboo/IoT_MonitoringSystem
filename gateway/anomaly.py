"""T09, FR7. Anomaly detection per cold unit on the gateway.

One Isolation Forest (scikit-learn) per unit, trained on this group's normal data.
A z-score rule is the baseline for comparison, not the model that earns the points.

Features on each 10-minute window:
  mean and slope of temperature
  temperature recovery time after the door closes
  number and length of door openings
  deviation from the same hour's average

Output: anomaly_score from 0 to 1 every window.
ai_event is slow_recovery or unusual_door_pattern when the score passes a cut-off.
"""

from datetime import datetime
from pathlib import Path

import joblib
import numpy as np
from sklearn.ensemble import IsolationForest

WINDOW_S = 600
MIN_READINGS = 5
CUTOFF = 0.5
MODEL_DIR = Path(__file__).resolve().parent / "models"

FEATURES = ["mean", "slope", "recovery_s", "door_count", "door_open_s", "hour_dev"]
DOOR_FEATURES = ["door_count", "door_open_s"]

_models = {}


# Feature engineering (Chou, Learning Lifecycle): each window becomes one feature vector.
def window_features(rows, hour_avg=None):
    """rows: list of (ts_s, temperature, door_open), oldest first. None if too few readings."""
    temps = [(ts, t) for ts, t, _ in rows if t is not None]
    if len(temps) < MIN_READINGS:
        return None
    ts = np.array([x[0] for x in temps])
    t = np.array([x[1] for x in temps])
    mean = float(t.mean())
    slope = float(np.polyfit((ts - ts[0]) / 60.0, t, 1)[0]) if ts[-1] > ts[0] else 0.0

    door_count = 0
    door_open_s = 0.0
    recovery_s = 0.0
    opened_at = None
    before = None  # temperature just before the door opened
    end = rows[-1][0]
    last_t = None
    for i, (when, temp, door) in enumerate(rows):
        if door and opened_at is None:
            opened_at = when
            before = last_t
            door_count += 1
        elif not door and opened_at is not None:
            door_open_s += when - opened_at
            opened_at = None
            if before is not None:
                recovery_s = max(recovery_s, _recovery(rows[i:], before, end))
        if temp is not None:
            last_t = temp
    if opened_at is not None:
        door_open_s += end - opened_at

    hour = datetime.fromtimestamp(rows[0][0]).hour
    hour_dev = 0.0
    if hour_avg:
        hour_dev = mean - hour_avg.get(hour, hour_avg.get("all", mean))

    return {
        "mean": mean,
        "slope": slope,
        "recovery_s": recovery_s,
        "door_count": door_count,
        "door_open_s": door_open_s,
        "hour_dev": hour_dev,
    }


def _recovery(rows, before, end):
    # seconds from the door closing until the temperature is back near where it was
    closed_at = rows[0][0]
    for when, temp, _ in rows:
        if temp is not None and temp <= before + 0.3:
            return when - closed_at
    return end - closed_at


def make_windows(rows, step_s=60):
    """Cut a long series into 10-minute windows (start time, rows)."""
    if not rows:
        return []
    windows = []
    start = rows[0][0]
    i = 0
    while start + WINDOW_S <= rows[-1][0]:
        while rows[i][0] < start:
            i += 1
        j = i
        while j < len(rows) and rows[j][0] < start + WINDOW_S:
            j += 1
        windows.append((start, rows[i:j]))
        start += step_s
    return windows


def fit(unit_name, windows):
    """Train one Isolation Forest for this unit. windows: list of row lists."""
    by_hour = {}
    for w in windows:
        f = window_features(w)
        if f:
            by_hour.setdefault(datetime.fromtimestamp(w[0][0]).hour, []).append(f["mean"])
    hour_avg = {hour: float(np.mean(means)) for hour, means in by_hour.items()}
    hour_avg["all"] = float(np.mean([m for means in by_hour.values() for m in means]))

    feats = [window_features(w, hour_avg) for w in windows]
    X = np.array([[f[k] for k in FEATURES] for f in feats if f])
    model = IsolationForest(n_estimators=200, contamination=0.02, random_state=1)
    model.fit(X)

    temps = [t for w in windows for _, t, _ in w if t is not None]
    saved = {
        "model": model,
        "hour_avg": hour_avg,
        # used to pick which ai_event fits best
        "feat_mean": X.mean(axis=0),
        "feat_std": X.std(axis=0) + 1e-6,
        # z-score baseline
        "temp_mean": float(np.mean(temps)),
        "temp_std": float(np.std(temps)) + 1e-6,
    }
    _models[unit_name] = saved
    return saved


def save(unit_name):
    MODEL_DIR.mkdir(exist_ok=True)
    joblib.dump(_models[unit_name], MODEL_DIR / f"{unit_name}.joblib")


def load(unit_name):
    """Load a saved model. False if this unit has not been trained yet."""
    path = MODEL_DIR / f"{unit_name}.joblib"
    if not path.exists():
        return False
    _models[unit_name] = joblib.load(path)
    return True


# Deployment step of the CRISP cycle (Chou, Learning Lifecycle): the gateway calls this live.
def score_window(unit_name, window):
    """Return (anomaly_score, ai_event) for one window, or None if it can't be scored."""
    m = _models.get(unit_name)
    if m is None:
        return None
    f = window_features(window, m["hour_avg"])
    if f is None:
        return None
    x = np.array([[f[k] for k in FEATURES]])
    # decision_function is < 0 for outliers; squash it to 0..1 so 0.5 is the model's own cut
    d = float(m["model"].decision_function(x)[0])
    score = round(float(1.0 / (1.0 + np.exp(20 * d))), 3)
    if score < CUTOFF:
        return score, None

    z = (x[0] - m["feat_mean"]) / m["feat_std"]
    z = dict(zip(FEATURES, z))
    door = max(z[k] for k in DOOR_FEATURES)
    temp = max(z["slope"], z["recovery_s"], z["mean"], z["hour_dev"])
    return score, "unusual_door_pattern" if door > temp else "slow_recovery"


def zscore_flag(unit_name, window, limit=3.0):
    """Baseline for TC10: flag the window if any reading is more than 3 std from normal."""
    m = _models[unit_name]
    for _, t, _ in window:
        if t is not None and abs(t - m["temp_mean"]) / m["temp_std"] > limit:
            return True
    return False
