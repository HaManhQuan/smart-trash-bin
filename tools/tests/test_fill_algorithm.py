"""Same scenarios as firmware/test/test_fill: keeps the Python reference in step with the firmware."""

import pytest

from fill_algorithm import Estimator


def cm(pct: float) -> float:
    """Default calibration: empty 30 cm, full 5 cm -> 1 cm = 4 %."""
    return 30.0 - pct / 4.0


class Run:
    def __init__(self):
        self.est = Estimator()
        self.res = None
        self.events = []

    def measure(self, a, b, cycle="none"):
        self.res, self.events = self.est.update((cm(a), cm(b)), cycle)

    def raw(self, a, b, cycle="none"):
        self.res, self.events = self.est.update((a, b), cycle)

    def get(self, t):
        return next((e for e in self.events if e["type"] == t), None)


def test_point_fill_matches_outline_example():
    e = Estimator()
    assert e.point_fill(0, 10.0) == pytest.approx(80.0)
    assert e.point_fill(0, 40.0) == 0
    assert e.point_fill(0, 3.0) == 100


def test_vol_combines_avg_and_peak():
    r = Run()
    r.measure(20, 60)
    assert (r.res.avg, r.res.peak, r.res.vol) == pytest.approx((40, 60, 50))


def test_K3_light_item():
    r = Run()
    r.measure(20, 20)
    r.measure(20.5, 20, "person")
    assert r.get("deposit")["size"] == "light"
    assert r.res.level == "LOW"


def test_K4_small_items_each_counted():
    r = Run()
    r.measure(0, 0)
    count = 0
    for i in range(1, 21):
        r.measure(i * 2.5, i * 2.5, "person")
        count += r.get("deposit") is not None
    assert count == 20


def test_K5_bulky_and_compress_hint():
    r = Run()
    r.measure(50, 50)
    r.measure(75, 75, "person")
    assert r.get("deposit")["size"] == "bulky"
    assert r.res.hint == "compress"


def test_K5_bulky_item_that_sinks():
    r = Run()
    r.measure(30, 30)
    r.measure(50, 50, "person")
    assert r.res.hint == "none"
    r.measure(70, 70, "person")
    r.measure(65, 65)
    assert r.get("settled")
    assert r.res.hint == "compress"


def test_K6_pile_suggests_levelling_not_full():
    r = Run()
    for _ in range(4):
        r.measure(95, 40)
    assert r.res.hint == "level"
    assert r.res.level != "FULL"


def test_K7_slow_sinking():
    r = Run()
    r.measure(50, 50)
    r.measure(49, 49)
    r.measure(48, 48)
    assert r.get("settled") is None
    r.measure(46.5, 46.5)
    assert r.get("settled")


def test_full_confirmation_and_hysteresis():
    r = Run()
    r.measure(85, 85)
    r.measure(85, 85)
    assert r.res.level == "HIGH"
    r.measure(85, 85)
    assert r.res.level == "FULL" and r.get("full")
    r.measure(75, 75)
    assert r.res.level == "FULL"
    r.measure(69, 69)
    assert r.res.level == "HIGH" and r.get("full_cleared")


def test_lower_level_hysteresis():
    r = Run()
    r.measure(41, 41)
    r.measure(38.5, 38.5)
    assert r.res.level == "MEDIUM"
    r.measure(36, 36)
    assert r.res.level == "LOW"


def test_K9_emptied():
    r = Run()
    for _ in range(3):
        r.measure(90, 90)
    r.measure(2, 2, "person")
    assert r.get("emptied") and r.get("full_cleared")
    assert r.get("deposit") is None
    assert r.res.level == "EMPTY"


def test_remote_open_without_change():
    r = Run()
    r.measure(30, 30)
    r.measure(30.5, 30, "remote")
    assert r.get("deposit") is None


def test_sensor_fault_and_recovery():
    r = Run()
    r.raw(20, -1)
    r.raw(20, -1)
    assert r.get("sensor_fault") is None
    r.raw(20, -1)
    assert r.get("sensor_fault")["sensor"] == "B"
    assert r.res.vol == pytest.approx(40)
    r.raw(20, 20)
    assert r.get("sensor_ok")


def test_both_invalid():
    r = Run()
    r.raw(0, 99)
    assert not r.res.valid


def test_calibrate():
    r = Run()
    r.est.calibrate_empty((28.0, 29.0))
    r.raw(28.0, 29.0)
    assert r.res.vol == pytest.approx(0)
    assert r.res.level == "EMPTY"
