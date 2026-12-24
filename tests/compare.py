"""Check that the C features/model (host_test) match the Python ones.

Usage (from tests/):  python compare.py ../tools/data/walking__XXXX.csv
"""
import os
import subprocess
import sys

import numpy as np

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(here, "..", "tools"))
from csi_common import windows_features

exe = os.path.join(here, "host_test.exe" if os.name == "nt" else "host_test")

arr = np.loadtxt(sys.argv[1], delimiter=",", skiprows=1, ndmin=2)
rssi, amp = arr[:, 1], arr[:, 2:].astype(int)

text = [str(amp.shape[1])] + [f"{int(r)} " + " ".join(map(str, a)) for r, a in zip(rssi, amp)]
out = subprocess.run([exe], input="\n".join(text) + "\n",
                     capture_output=True, text=True, check=True).stdout.splitlines()

ref = windows_features(amp, rssi)
assert len(out) == len(ref), f"C made {len(out)} windows, Python made {len(ref)}"

worst = 0.0
for row, f_ref in zip(out, ref):
    parts = row.split()
    f_c = np.array([float(x) for x in parts[1:parts.index("P")]])
    worst = max(worst, np.max(np.abs(f_c - f_ref) / (np.abs(f_ref) + 1e-3)))
print("windows:", len(out), "| max relative feature error:", worst)
print("OK" if worst < 1e-3 else "MISMATCH")
