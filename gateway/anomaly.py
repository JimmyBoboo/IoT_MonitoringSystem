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


def fit(unit_name, windows):
    """TODO: train one Isolation Forest for this unit."""
    raise NotImplementedError("anomaly.fit is not implemented")


def score_window(unit_name, window):
    """TODO: return anomaly_score and an optional ai_event."""
    raise NotImplementedError("anomaly.score_window is not implemented")
