"""Python reference of firmware/lib/fill_logic (same rules, same defaults).

Used by the simulator and to try thresholds on recorded data before changing the firmware:

    from fill_algorithm import Estimator, Config
    est = Estimator(Config(alpha=0.6))
    result, events = est.update((18.2, 21.0), cycle="person")
"""

from __future__ import annotations

from dataclasses import dataclass, field

LEVELS = ["UNKNOWN", "EMPTY", "LOW", "MEDIUM", "HIGH", "FULL"]


@dataclass
class Config:
    empty_cm: list = field(default_factory=lambda: [30.0, 30.0])
    full_cm: float = 5.0
    max_valid_cm: float = 45.0
    alpha: float = 0.5

    full_on: float = 80.0
    full_confirm: int = 3
    full_off: float = 70.0
    level_bounds: tuple = (10.0, 40.0, 65.0)
    level_hyst: float = 3.0

    deposit_min: float = 2.0
    deposit_medium: float = 6.0
    deposit_bulky: float = 15.0
    settle_min: float = 3.0
    emptied_drop: float = 25.0
    emptied_max: float = 15.0
    uneven_diff: float = 15.0
    uneven_min_peak: float = 50.0
    compress_min_vol: float = 60.0
    fault_after: int = 3


@dataclass
class Result:
    valid: bool
    fill: list
    avg: float = 0.0
    peak: float = 0.0
    vol: float = 0.0
    level: str = "UNKNOWN"
    hint: str = "none"


def _clamp(v: float) -> float:
    return max(0.0, min(100.0, v))


class Estimator:
    """Feed one measurement per call: median distances (cm) of sensors A and B, <= 0 if invalid.

    cycle: "none" (lid stayed closed), "person" (opened by someone), "remote" (opened from dashboard).
    Returns (Result, events) where events are dicts like {"type": "deposit", "delta": 4.0, "size": "small"}.
    """

    def __init__(self, cfg: Config | None = None):
        self.cfg = cfg or Config()
        self.has_baseline = False
        self.baseline = 0.0
        self.level = "UNKNOWN"
        self.full_count = 0
        self.invalid_count = [0, 0]
        self.faulty = [False, False]
        self.hint = "none"
        self.last_was_bulky = False

    def point_fill(self, i: int, d: float) -> float:
        span = self.cfg.empty_cm[i] - self.cfg.full_cm
        if span <= 0:
            return 0.0
        return _clamp((self.cfg.empty_cm[i] - d) / span * 100.0)

    def calibrate_empty(self, distances) -> None:
        for i, d in enumerate(distances):
            if self.cfg.full_cm < d <= self.cfg.max_valid_cm:
                self.cfg.empty_cm[i] = d
        self.has_baseline = False
        self.hint = "none"
        self.last_was_bulky = False
        self.full_count = 0
        self.level = "UNKNOWN"

    def _raw_level(self, vol: float) -> str:
        b = self.cfg.level_bounds
        if vol < b[0]:
            return "EMPTY"
        if vol < b[1]:
            return "LOW"
        if vol < b[2]:
            return "MEDIUM"
        return "HIGH"

    def _lower_bound(self, level: str) -> float:
        b = self.cfg.level_bounds
        return {"LOW": b[0], "MEDIUM": b[1], "HIGH": b[2]}.get(level, 0.0)

    def _classify(self, vol: float) -> str:
        raw = self._raw_level(vol)
        if self.level in ("UNKNOWN", "FULL") or LEVELS.index(raw) >= LEVELS.index(self.level):
            return raw
        if vol < self._lower_bound(self.level) - self.cfg.level_hyst:
            return raw
        return self.level

    def _size(self, delta: float) -> str:
        c = self.cfg
        if delta >= c.deposit_bulky:
            return "bulky"
        if delta >= c.deposit_medium:
            return "medium"
        if delta >= c.deposit_min:
            return "small"
        return "light"

    def update(self, distances, cycle: str = "none"):
        c = self.cfg
        events = []
        fills = []
        for i, d in enumerate(distances):
            if d is not None and 0 < d <= c.max_valid_cm:
                self.invalid_count[i] = 0
                if self.faulty[i]:
                    self.faulty[i] = False
                    events.append({"type": "sensor_ok", "sensor": "AB"[i]})
                fills.append(self.point_fill(i, d))
            else:
                fills.append(None)
                self.invalid_count[i] += 1
                if not self.faulty[i] and self.invalid_count[i] >= c.fault_after:
                    self.faulty[i] = True
                    events.append({"type": "sensor_fault", "sensor": "AB"[i]})

        valid = [f for f in fills if f is not None]
        if not valid:
            return Result(False, fills, level=self.level, hint=self.hint), events

        avg = sum(valid) / len(valid)
        peak = max(valid)
        vol = c.alpha * avg + (1 - c.alpha) * peak

        if not self.has_baseline:
            self.has_baseline = True
            self.baseline = vol
        else:
            delta = vol - self.baseline
            if -delta >= c.emptied_drop and vol <= c.emptied_max:
                events.append({"type": "emptied", "fill_vol": vol})
                self.hint = "none"
                self.last_was_bulky = False
                self.baseline = vol
            elif cycle == "person" or (cycle == "remote" and delta >= c.deposit_min):
                d = max(delta, 0.0)
                size = self._size(d)
                events.append({"type": "deposit", "delta": round(d, 1), "size": size})
                self.last_was_bulky = size == "bulky"
                if self.last_was_bulky and vol >= c.compress_min_vol:
                    self.hint = "compress"
                self.baseline = vol
            elif cycle == "none":
                if -delta >= c.settle_min:
                    events.append({"type": "settled", "delta": round(-delta, 1)})
                    if self.last_was_bulky and vol >= c.compress_min_vol:
                        self.hint = "compress"
                    self.baseline = vol
                elif delta >= c.settle_min:
                    self.baseline = vol
            else:
                self.baseline = vol

        if peak - avg >= c.uneven_diff and peak >= c.uneven_min_peak:
            self.hint = "level"
        elif self.hint == "level" or vol < c.compress_min_vol:
            self.hint = "none"

        full_metric = avg if self.hint == "level" else vol
        self.full_count = self.full_count + 1 if full_metric >= c.full_on else 0
        if self.level == "FULL":
            if full_metric <= c.full_off:
                self.level = self._raw_level(vol)
                events.append({"type": "full_cleared", "fill_vol": vol})
        elif self.full_count >= c.full_confirm:
            self.level = "FULL"
            events.append({"type": "full", "fill_vol": vol})
        else:
            self.level = self._classify(vol)

        return Result(True, fills, avg, peak, vol, self.level, self.hint), events
