"""Simulated smart bin: publishes the same MQTT topics and payloads as the ESP32 firmware.

Lets the broker / Node-RED / dashboard be built and demoed before the hardware is ready.

    python tools/simulator.py --user bin01 --password <pw>               # random visits, forever
    python tools/simulator.py --scenario demo --speed 5                  # scripted run of the test cases
    python tools/simulator.py --scenario demo --speed 5 --crash-at 120   # drop the connection -> LWT offline

Commands from the dashboard (<prefix>/cmd): open, close, calibrate, measure.
"""

from __future__ import annotations

import argparse
import json
import random
import threading
import time

import paho.mqtt.client as mqtt

from fill_algorithm import Estimator

EMPTY_CM, FULL_CM = 30.0, 5.0
ITEM_DELTA = {"light": 0.6, "small": 3.0, "medium": 9.0, "bulky": 20.0}


class SimBin:
    def __init__(self, args):
        self.args = args
        self.device = args.device
        self.prefix = f"smartbin/{self.device}"
        self.est = Estimator()
        self.fill = [0.0, 0.0]  # true fill % under sensor A / B
        self.sinking = 0.0  # % that will settle later (compressible bulky items)
        self.lid = "closed"
        self.cycle = "none"
        self.deposits = 0
        self.result = None
        self.fault_b = False
        self.lock = threading.Lock()
        self.start = time.time()

        self.client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=f"smartbin-{self.device}-sim")
        if args.user:
            self.client.username_pw_set(args.user, args.password)
        self.client.will_set(f"{self.prefix}/status", "offline", qos=1, retain=True)
        self.client.on_connect = self.on_connect
        self.client.on_message = self.on_message
        self.client.reconnect_delay_set(1, 5)

    # ---------- MQTT ----------
    def on_connect(self, client, userdata, flags, reason_code, properties):
        print(f"[mqtt] connected: {reason_code}")
        client.publish(f"{self.prefix}/status", "online", qos=1, retain=True)
        client.subscribe(f"{self.prefix}/cmd", qos=1)

    def on_message(self, client, userdata, msg):
        text = msg.payload.decode(errors="replace")
        try:
            cmd = json.loads(text).get("cmd", "")
        except (ValueError, AttributeError):
            cmd = text.strip()
        print(f"[cmd] {cmd}")
        if cmd == "open":
            threading.Thread(target=self.remote_open, daemon=True).start()
        elif cmd == "close":
            self.set_lid("closed")
        elif cmd == "calibrate":
            with self.lock:
                self.est.calibrate_empty(self.distances())
            self.event({"type": "calibrated", "empty_a": EMPTY_CM, "empty_b": EMPTY_CM})
            self.measure()
        elif cmd == "measure":
            self.measure()

    def pub(self, sub: str, payload: dict, qos: int = 1):
        payload = {**payload, "id": self.device}
        data = json.dumps(payload)
        self.client.publish(f"{self.prefix}/{sub}", data, qos=qos)
        print(f"[pub] {sub} {data}")

    def event(self, payload: dict):
        self.pub("event", payload)

    # ---------- model ----------
    def sleep(self, seconds: float):
        time.sleep(seconds / self.args.speed)

    def distances(self):
        d = []
        for i, f in enumerate(self.fill):
            if i == 1 and self.fault_b:
                d.append(-1.0)
                continue
            dist = EMPTY_CM - f / 100.0 * (EMPTY_CM - FULL_CM)
            d.append(round(dist + random.gauss(0, 0.25), 1))
        return d

    def set_lid(self, state: str):
        if self.lid != state:
            self.lid = state
            self.telemetry()

    def measure(self):
        with self.lock:
            res, events = self.est.update(self.distances(), self.cycle)
            self.cycle = "none"
            self.result = res
        for e in events:
            t = e["type"]
            if t == "deposit":
                self.deposits += 1
                self.event({**e, "fill_vol": round(res.vol)})
            elif t in ("settled",):
                self.event({**e, "fill_vol": round(res.vol)})
            elif t == "emptied":
                self.event({"type": t, "fill_vol": round(e["fill_vol"])})
            elif t in ("full", "full_cleared"):
                self.pub("alert", {"type": t, "fill_vol": round(e["fill_vol"])})
            else:  # sensor_fault / sensor_ok
                self.pub("alert", e)
        self.telemetry()

    def telemetry(self):
        r = self.result
        p = {
            "fill_vol": round(r.vol) if r and r.valid else None,
            "state": r.level if r else "UNKNOWN",
            "lid": self.lid,
            "hint": r.hint if r else "none",
            "deposits": self.deposits,
            "rssi": random.randint(-70, -55),
            "uptime": int(time.time() - self.start),
        }
        if r and r.valid:
            p["fill_avg"] = round(r.avg)
            p["fill_peak"] = round(r.peak)
            p["fill_a"] = None if r.fill[0] is None else round(r.fill[0])
            p["fill_b"] = None if r.fill[1] is None else round(r.fill[1])
        self.pub("telemetry", p, qos=0)

    def lid_cycle(self, why: str, action):
        self.cycle = why if why == "person" or self.cycle == "none" else self.cycle
        self.set_lid("opening")
        self.sleep(0.8)
        self.set_lid("open")
        action()
        self.sleep(5 + random.uniform(0, 2))  # closes 5 s after the person left
        self.set_lid("closing")
        self.sleep(0.8)
        self.set_lid("closed")
        self.sleep(3)  # settle
        self.measure()

    def remote_open(self):
        self.cycle = "remote" if self.cycle == "none" else self.cycle
        self.set_lid("opening")
        self.sleep(0.8)
        self.set_lid("open")

    def drop(self, size: str, side: float | None = None):
        """side: share of the item landing under sensor A (0..1); None = spread evenly."""
        delta = ITEM_DELTA[size] * random.uniform(0.8, 1.2)
        share = 0.5 if side is None else side
        self.fill[0] = min(100.0, self.fill[0] + delta * 2 * share)
        self.fill[1] = min(100.0, self.fill[1] + delta * 2 * (1 - share))
        if size == "bulky":
            self.sinking += delta * 0.3

    def visit(self, size: str, side: float | None = None):
        print(f"\n>>> visit: {size} item")
        self.lid_cycle("person", lambda: self.drop(size, side))

    def settle(self):
        if self.sinking > 0:
            s = self.sinking
            self.sinking = 0
            self.fill = [max(0.0, f - s) for f in self.fill]

    def empty(self):
        print("\n>>> staff empties the bin")
        self.lid_cycle("person", lambda: self.fill.__setitem__(slice(None), [0.0, 0.0]))

    def jam(self):
        print("\n>>> bulky item blocks the lid")
        self.set_lid("closing")
        self.sleep(2)
        self.set_lid("jammed")
        self.event({"type": "lid_jam"})
        self.sleep(20)
        self.set_lid("closing")
        self.sleep(1)
        self.set_lid("closed")
        self.event({"type": "lid_jam_cleared"})

    # ---------- scenarios ----------
    def heartbeat(self):
        while True:
            self.sleep(10)
            if self.lid == "closed":
                self.settle()
                self.measure()  # periodic re-measure + telemetry
            else:
                self.telemetry()

    def run_random(self):
        while True:
            self.sleep(random.uniform(8, 25))
            if self.result and self.result.level == "FULL" and random.random() < 0.5:
                self.empty()
                continue
            size = random.choices(["light", "small", "medium", "bulky"], [4, 5, 3, 1])[0]
            side = random.choice([None, None, 0.8, 0.2])
            self.visit(size, side)

    def run_demo(self):
        steps = [
            ("K3: light packaging x3", lambda: [self.visit("light") for _ in range(3)]),
            ("K4: small items x4", lambda: [self.visit("small") for _ in range(4)]),
            ("K5: bulky compressible box", lambda: self.visit("bulky")),
            ("K7: settling after 1 min", lambda: (self.sleep(30), self.settle(), self.measure())),
            ("K6: pile under one sensor", lambda: [self.visit("medium", side=1.0) for _ in range(3)]),
            ("K5: lid jam", self.jam),
            ("fill up to FULL", lambda: [self.visit("medium") for _ in range(6)]),
            ("FULL confirmation", lambda: [(self.sleep(10), self.measure()) for _ in range(3)]),
            ("K9: emptied", self.empty),
            ("sensor B fault", self.sensor_fault),
        ]
        for title, step in steps:
            print(f"\n===== {title} =====")
            step()
            self.sleep(5)
        print("\n===== demo finished, continuing with random visits =====")
        self.run_random()

    def sensor_fault(self):
        self.fault_b = True
        for _ in range(3):
            self.sleep(5)
            self.measure()
        self.fault_b = False
        self.sleep(5)
        self.measure()

    def crash_after(self, seconds: float):
        time.sleep(seconds)
        print("\n>>> simulating power loss: socket closed without DISCONNECT (broker sends LWT)")
        sock = self.client.socket()
        if sock:
            sock.close()

    def run(self):
        self.client.connect(self.args.host, self.args.port, keepalive=5)
        self.client.loop_start()
        time.sleep(1)
        self.measure()
        threading.Thread(target=self.heartbeat, daemon=True).start()
        if self.args.crash_at:
            threading.Thread(target=self.crash_after, args=(self.args.crash_at,), daemon=True).start()
        try:
            if self.args.scenario == "demo":
                self.run_demo()
            else:
                self.run_random()
        except KeyboardInterrupt:
            self.client.publish(f"{self.prefix}/status", "offline", qos=1, retain=True).wait_for_publish(2)
            self.client.disconnect()


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--host", default="localhost")
    p.add_argument("--port", type=int, default=1883)
    p.add_argument("--user", default="bin01")
    p.add_argument("--password", default="")
    p.add_argument("--device", default="bin01")
    p.add_argument("--scenario", choices=["random", "demo"], default="random")
    p.add_argument("--speed", type=float, default=1.0, help="time compression factor (5 = 5x faster)")
    p.add_argument("--crash-at", type=float, default=0, help="seconds before simulating a power loss (LWT)")
    p.add_argument("--seed", type=int)
    args = p.parse_args()
    if args.seed is not None:
        random.seed(args.seed)
    SimBin(args).run()


if __name__ == "__main__":
    main()
