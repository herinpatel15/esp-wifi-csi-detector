import argparse
import datetime
import os
import time 

import serial

from csi_common import parse_csi_line

def record(port, baud, label, seconds, outdir, note=None):
    os.makedirs(outdir, exist_ok=True)
    stamp = datetime.datetime.now().strftime("%Y%m%d_%H%M%S")
    path = os.path.join(outdir, f"{label}__{stamp}.csv")

    ser = serial.Serial(port, baud, timeout=1)
    ser.reset_input_buffer()
    f, n_sub, count = None, None, 0
    t_end = time.time() + seconds

    try:
        while time.time() < t_end:
            raw = ser.readline().decode("utf-8", errors="ignore")
            parsed = parse_csi_line(raw)
            if parsed is None:
                continue
            ts, rssi, amp = parsed
            if n_sub is None:
                n_sub = len(amp)
                f = open(path, "w")
                f.write("ts_ms,rssi," + ",".join(f"a{i}" for i in range(n_sub)) + "\n")
            if len(amp) != n_sub:
                continue
            f.write(f"{ts},{rssi}," + ",".join(str(int(v)) for v in amp) + "\n")
            count += 1 
            if count % 50 == 0:
                print(f"\r{label}: {count} packets", end="", flush=True)
    finally:
        ser.close()
        if f:
            f.close()
    print(f"\nsaved {count} packets -> {path if count else '(nothing, no data arrived)'}")
    rate = count / seconds if seconds else 0
    if count and not 40 <= rate <= 60:       # the model assumes about 50 packets/s
        print(f"WARNING: {rate:.0f} packets/s (should be about 50). Unstable Wi-Fi source: "
              f"delete this file and record again.")
    if note and count:                       # one line per session, e.g. "two people walking, evening"
        with open(os.path.join(outdir, "notes.txt"), "a", encoding="utf-8") as nf:
            nf.write(f"{os.path.basename(path)}: {note}\n")


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", required=True)          # COM5, /dev/ttyUSB0 ...
    ap.add_argument("--baud", type=int, default=921600)
    ap.add_argument("--label", required=True)         # empty / still / walking
    ap.add_argument("--seconds", type=int, default=120)
    ap.add_argument("--out", default="data")
    ap.add_argument("--note", help="what happened in this session, saved to <out>/notes.txt")
    a = ap.parse_args()
    record(a.port, a.baud, a.label, a.seconds, a.out, a.note)