"""Live charts of the CSI stream.

  --mode collect   raw data: signal heatmap, movement level, RSSI   (firmware CSI_MODE_INFER 0)
  --mode predict   the board's decision over time + motion features (firmware CSI_MODE_INFER 1)

Usage:
  uv run live_plot.py --port COM9 --mode collect
  uv run live_plot.py --port COM9 --mode predict
  uv run live_plot.py --replay data/walking__20261027_125112.csv     (collect charts, no board needed)

Close the serial monitor and collect.py first: a COM port can only be open once.
"""
import argparse
import collections
import csv
import glob
import os
import threading
import time

import matplotlib.pyplot as plt
import numpy as np
from matplotlib.animation import FuncAnimation

from csi_common import FEATURE_NAMES, WIN, normalize_packets, parse_csi_line, windows_features

SHOW_PACKETS = 300       # packets kept in collect mode (about 6 s at 50/s)
SHOW_WINDOWS = 120       # predictions kept in predict mode (about 2 min at 1/s)
SMOOTH = 25              # packets averaged for the movement line (0.5 s)
F = {n: i for i, n in enumerate(FEATURE_NAMES)}
REF_COLORS = ["tab:green", "tab:blue", "tab:orange", "tab:red", "tab:purple", "tab:brown"]


class Feed:
    """Holds the latest data. A reader thread writes, the plot reads."""

    def __init__(self, mode):
        self.mode = mode
        self.lock = threading.Lock()
        self.ts = collections.deque(maxlen=SHOW_PACKETS)
        self.amp = collections.deque(maxlen=SHOW_PACKETS)
        self.rssi = collections.deque(maxlen=SHOW_PACKETS)
        self.feat = collections.deque(maxlen=SHOW_WINDOWS)       # 7 features per prediction
        self.conf = collections.deque(maxlen=SHOW_WINDOWS)
        self.labels = collections.deque(maxlen=SHOW_WINDOWS)
        self.pkts = 0
        self.rate = 0.0
        self._tick = (time.time(), 0)
        self.error = None

    def add_csi(self, ts, rssi, amp):
        with self.lock:
            self.ts.append(ts)
            self.amp.append(amp)
            self.rssi.append(rssi)
            self.pkts += 1

    def add_pred(self, ts, name, conf, feats):
        with self.lock:
            self.feat.append(feats)
            self.conf.append(conf)
            self.labels.append(name)
            self.pkts += 1

    def update_rate(self):
        now = time.time()
        t0, n0 = self._tick
        if now - t0 >= 1.0:
            self.rate = (self.pkts - n0) / (now - t0)
            self._tick = (now, self.pkts)


def parse_pred(line):
    """'PRED,ts,label,conf,f0..f6' -> (ts, label, conf, features) or None."""
    p = line.strip().split(",")
    if len(p) < 4 + len(FEATURE_NAMES) or p[0] != "PRED":
        return None
    try:
        return int(p[1]), p[2], int(p[3]), np.array([float(x) for x in p[4:4 + len(FEATURE_NAMES)]])
    except ValueError:
        return None


def handle_line(feed, raw):
    if feed.mode == "predict":
        r = parse_pred(raw)
        if r:
            feed.add_pred(*r)
    else:
        r = parse_csi_line(raw)
        if r:
            feed.add_csi(*r)


def read_serial(feed, port, baud, stop):
    import serial
    try:
        ser = serial.Serial(port, baud, timeout=1)
    except serial.SerialException as e:
        feed.error = f"cannot open {port}: {e}"
        return
    ser.reset_input_buffer()
    try:
        while not stop.is_set():
            handle_line(feed, ser.readline().decode("utf-8", errors="ignore"))
    finally:
        ser.close()


def read_replay(feed, path, speed, stop):
    with open(path, newline="") as f:
        rows = list(csv.reader(f))[1:]
    while not stop.is_set():                     # loop forever
        for row in rows:
            if stop.is_set():
                return
            amp = np.array([int(float(v)) for v in row[2:]], dtype=np.uint8)
            feed.add_csi(int(float(row[0])), int(float(row[1])), amp)
            time.sleep(0.02 / speed)             # recordings are ~50 packets/s


def load_reference(data_dir):
    """Typical movement level of each label in your recordings: {label: mean_absdiff}."""
    ref = {}
    for path in sorted(glob.glob(os.path.join(data_dir, "*.csv"))):
        label = os.path.basename(path).split("__")[0]
        arr = np.loadtxt(path, delimiter=",", skiprows=1, ndmin=2)
        if arr.shape[0] < WIN * 2:
            continue
        vals = windows_features(arr[:, 2:], arr[:, 1], ts=arr[:, 0])[:, F["mean_absdiff"]]
        ref.setdefault(label, []).append(vals.mean())
    return {k: float(np.mean(v)) for k, v in ref.items()}


def movement_series(amp):
    """Per-packet change of the signal (mean |difference| to the previous packet), smoothed."""
    _, _, norm = normalize_packets(amp)                  # same cleaning as the model's features
    if norm.shape[1] == 0:
        return np.zeros(0)
    d = np.abs(np.diff(norm, axis=0)).mean(axis=1)
    if len(d) >= SMOOTH:
        d = np.convolve(d, np.ones(SMOOTH) / SMOOTH, mode="valid")
    return d


def build_collect_figure(feed, ref):
    fig, (ax_h, ax_m, ax_r) = plt.subplots(3, 1, figsize=(11, 9), height_ratios=[3, 2, 1.3],
                                           gridspec_kw={"hspace": 0.5})
    fig.subplots_adjust(top=0.9, bottom=0.07, left=0.08, right=0.92)

    heat = ax_h.imshow(np.zeros((2, 2)), aspect="auto", origin="lower", cmap="viridis", vmin=0, vmax=40)
    ax_h.set_title("1. Wi-Fi signal strength per frequency (subcarrier).  "
                   "Steady stripes = calm room, changing patterns = movement", fontsize=10, loc="left")
    ax_h.set_ylabel("subcarrier")
    ax_h.set_xlabel("seconds ago")
    fig.colorbar(heat, ax=ax_h, pad=0.01, label="amplitude")

    (move_line,) = ax_m.plot([], [], color="tab:orange", lw=2)
    ax_m.set_title("2. Movement level (how much the signal changes).  Flat and low = nobody moving",
                   fontsize=10, loc="left")
    ax_m.set_ylabel("change per packet")
    ax_m.set_xlabel("seconds ago")
    ax_m.grid(alpha=0.3)
    for i, (name, v) in enumerate(sorted(ref.items(), key=lambda kv: kv[1])):
        c = REF_COLORS[i % len(REF_COLORS)]
        ax_m.axhline(v, color=c, ls="--", lw=1, alpha=0.8, label=f"{name} (typical {v:.1f})")
    if ref:
        ax_m.legend(title="dashed = your recordings", loc="upper right", fontsize=8, title_fontsize=8,
                    ncol=2, framealpha=0.9)

    (rssi_line,) = ax_r.plot([], [], color="tab:red")
    ax_r.set_title("3. Signal level from the router (RSSI).  Closer to 0 = stronger", fontsize=10, loc="left")
    ax_r.set_ylabel("dBm")
    ax_r.set_xlabel("seconds ago")
    ax_r.grid(alpha=0.3)

    title = fig.suptitle("", fontsize=13, fontweight="bold")

    def update(_):
        feed.update_rate()
        with feed.lock:
            ts, amp, rssi = list(feed.ts), list(feed.amp), list(feed.rssi)
        if feed.error:
            title.set_text(feed.error)
            title.set_color("red")
            return
        title.set_color("black")
        if len(amp) < 3:
            title.set_text("COLLECT   waiting for data...")
            return

        n_sub = len(amp[-1])
        keep = [i for i, a in enumerate(amp) if len(a) == n_sub]
        ts = np.array(ts)[keep] / 1000.0
        a = np.array([amp[i] for i in keep])
        rssi = np.array(rssi)[keep]
        t = ts - ts[-1]                                   # seconds, newest = 0
        span = max(-t[0], 0.5)

        active = np.where(a.max(axis=0) > 0)[0]           # hide subcarriers that are always 0 (unused)
        if len(active) == 0:
            return
        img = a[:, active].T
        heat.set_data(img)
        heat.set_extent([-span, 0, -0.5, len(active) - 0.5])
        heat.set_clim(0, max(float(np.percentile(img, 98)), 1))
        ax_h.set_xlim(-span, 0)
        ax_h.set_ylim(-0.5, len(active) - 0.5)
        ax_h.set_ylabel(f"active subcarrier ({len(active)} of {n_sub} used)")

        mv = movement_series(a)
        tm = t[len(t) - len(mv):]
        move_line.set_data(tm, mv)
        ax_m.set_xlim(-span, 0)
        top = max([float(mv.max())] + list(ref.values())) * 1.15 if len(mv) else 1
        ax_m.set_ylim(0, max(top, 0.5))

        rssi_line.set_data(t, rssi)
        ax_r.set_xlim(-span, 0)
        ax_r.set_ylim(rssi.min() - 3, rssi.max() + 3)

        now_mv = f"{mv[-1]:.1f}" if len(mv) else "-"
        title.set_text(f"COLLECT   {feed.rate:.0f} packets/s   movement now: {now_mv}   RSSI: {rssi[-1]:.0f} dBm")

    return fig, update


def build_predict_figure(feed):
    fig, (ax_l, ax_f) = plt.subplots(2, 1, figsize=(11, 8), height_ratios=[1.3, 1],
                                     gridspec_kw={"hspace": 0.5})
    fig.subplots_adjust(top=0.88, bottom=0.08, left=0.1, right=0.93)

    ax_l.set_title("1. What the board decided, once per second (bigger dot = more confident)",
                   fontsize=10, loc="left")
    ax_l.set_xlabel("seconds ago")
    ax_l.grid(alpha=0.3)

    ax_d = ax_f.twinx()          # mean_decorr is ~100x smaller than the others, so own axis
    lines = {
        "mean_absdiff": ax_f.plot([], [], label="mean_absdiff (packet-to-packet change)", color="tab:orange")[0],
        "mean_std": ax_f.plot([], [], label="mean_std (spread over time)", color="tab:blue")[0],
        "mean_decorr": ax_d.plot([], [], label="mean_decorr (pattern change, right axis)", color="tab:green")[0],
    }
    ax_f.set_title("2. Movement features the model sees.  Higher = more movement", fontsize=10, loc="left")
    ax_f.set_xlabel("seconds ago")
    ax_f.grid(alpha=0.3)
    ax_d.set_ylabel("mean_decorr", color="tab:green")
    ax_f.legend(handles=list(lines.values()), loc="upper left", fontsize=8)
    title = fig.suptitle("", fontsize=20, fontweight="bold")
    order, scat = [], [None]

    def update(_):
        with feed.lock:
            feat = np.array(feed.feat) if feed.feat else np.empty((0, len(FEATURE_NAMES)))
            conf, labels = list(feed.conf), list(feed.labels)
        if feed.error:
            title.set_text(feed.error)
            title.set_color("red")
            return
        if not len(feat):
            title.set_text("PREDICT   waiting for the board's first prediction (about 2 s)...")
            title.set_color("black")
            return

        for name in labels:
            if name not in order:
                order.append(name)
        order.sort()
        cmap = {n: REF_COLORS[i % len(REF_COLORS)] for i, n in enumerate(order)}
        x = -np.arange(len(labels) - 1, -1, -1).astype(float)          # 1 prediction per second
        y = [order.index(n) for n in labels]
        if scat[0] is not None:
            scat[0].remove()
        scat[0] = ax_l.scatter(x, y, s=np.array(conf) * 2.5, c=[cmap[n] for n in labels], alpha=0.85)
        ax_l.set_yticks(range(len(order)), order)
        ax_l.set_ylim(-0.7, len(order) - 0.3)
        ax_l.set_xlim(-SHOW_WINDOWS, 1)

        for name, col in (("mean_absdiff", "mean_absdiff"), ("mean_std", "mean_std")):
            lines[name].set_data(x, feat[:, F[col]])
        lines["mean_decorr"].set_data(x, feat[:, F["mean_decorr"]])
        ax_f.set_xlim(-SHOW_WINDOWS, 1)
        ax_f.set_ylim(0, max(feat[:, [F["mean_absdiff"], F["mean_std"]]].max() * 1.2, 1))
        ax_d.set_ylim(0, max(feat[:, F["mean_decorr"]].max() * 1.2, 1e-3))

        title.set_text(f"{labels[-1].upper()}  ({conf[-1]}%)")
        title.set_color(cmap[labels[-1]])

    return fig, update


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", help="COM9, /dev/ttyUSB0 ...")
    ap.add_argument("--baud", type=int, default=921600)
    ap.add_argument("--mode", choices=["collect", "predict"], default="collect",
                    help="collect = raw CSI charts (firmware CSI_MODE_INFER 0); "
                         "predict = the board's labels (firmware CSI_MODE_INFER 1)")
    ap.add_argument("--data", default="data", help="recordings used for the dashed reference lines (collect mode)")
    ap.add_argument("--no-ref", action="store_true", help="hide the dashed reference lines")
    ap.add_argument("--replay", help="play back a recorded CSV instead of using the board (collect charts)")
    ap.add_argument("--speed", type=float, default=1.0, help="replay speed factor")
    a = ap.parse_args()
    if not a.port and not a.replay:
        ap.error("give --port COM9 or --replay file.csv")
    if a.replay:
        a.mode = "collect"

    feed, stop = Feed(a.mode), threading.Event()
    reader = (read_replay, (feed, a.replay, a.speed, stop)) if a.replay else (read_serial, (feed, a.port, a.baud, stop))
    threading.Thread(target=reader[0], args=reader[1], daemon=True).start()

    if a.mode == "predict":
        fig, update = build_predict_figure(feed)
    else:
        fig, update = build_collect_figure(feed, {} if a.no_ref else load_reference(a.data))
    anim = FuncAnimation(fig, update, interval=200, cache_frame_data=False)   # noqa: F841 (keep a reference)
    try:
        plt.show()
    finally:
        stop.set()


if __name__ == "__main__":
    main()
