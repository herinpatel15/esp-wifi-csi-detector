"""Shared helpers for the CSI tools."""
import numpy as np

WIN = 200      # packets per window (4 s at 50 packets/s)
HOP = 50
NFEAT = 9
PKT_MS = 20                                  # one packet every 20 ms at 50 packets/s
MIN_SPAN_MS = int(WIN * PKT_MS * 0.75)       # a window must last 3.0 s ... 5.0 s (for WIN=200),
MAX_SPAN_MS = int(WIN * PKT_MS * 1.25)       # otherwise the packet rate was unstable and the features are not comparable
FEATURE_NAMES = ["mean_std", "max_std", "mean_absdiff", "total_std", "cv", "rssi_std", "mean_decorr",
                 "motion_var", "absdiff_p90"]


def normalize_packets(amp):
    """Clean a window of amplitudes. amp: (T, S).

    1. drop subcarriers that are 0 in every packet (unused guard bands)
    2. scale each packet so its average equals the window average (removes the packet-to-packet gain noise)

    Returns (raw_active (T, S'), packet_mean_raw (T,), normalised (T, S')). S' is 0 if everything is 0.
    """
    a = np.asarray(amp, dtype=np.float64)
    a = a[:, a.max(axis=0) > 0]
    if a.shape[1] == 0:
        return a, np.zeros(len(a)), a
    pm = a.mean(axis=1)
    level = pm.mean()
    sc = np.where(pm > 1e-6, level / np.where(pm > 1e-6, pm, 1.0), 1.0)
    return a, pm, a * sc[:, None]


def window_features(amp, rssi):
    """Features of ONE window. amp: (WIN, S) amplitudes, rssi: (WIN,)."""
    r = np.asarray(rssi, dtype=np.float64)
    raw, pm, a = normalize_packets(amp)
    if a.shape[1] == 0:
        return np.zeros(NFEAT)

    col_mean = a.mean(axis=0)
    col_std = a.std(axis=0)
    mean_std = col_std.mean()
    max_std = col_std.max()
    d = np.abs(np.diff(a, axis=0)).mean(axis=1)       # motion between each pair of packets
    mean_absdiff = d.mean()
    total_std = pm.std()                              # overall level (before scaling) per packet, then its spread
    cv = mean_std / (col_mean.mean() + 1e-6)
    rssi_std = r.std()

    # 1 - correlation between each packet and the one before it (across subcarriers)
    c = a - a.mean(axis=1, keepdims=True)
    x, y = c[1:], c[:-1]
    cov = (x * y).sum(axis=1)
    vx = (x * x).sum(axis=1)
    vy = (y * y).sum(axis=1)
    ok = (vx > 1e-9) & (vy > 1e-9)
    corr = np.where(ok, cov / np.sqrt(np.where(ok, vx * vy, 1.0)), 1.0)
    mean_decorr = (1.0 - corr).mean()

    motion_var = d.var()                              # how uneven the motion is over time
    absdiff_p90 = np.percentile(d, 90)                # strength of the busiest moments

    return np.array([mean_std, max_std, mean_absdiff, total_std,
                     cv, rssi_std, mean_decorr, motion_var, absdiff_p90])

def windows_features(amp, rssi, win=WIN, hop=HOP, ts=None):
    """Features for every window: starts at 0, hop, 2*hop, ...

    If ts (packet times in ms) is given, windows whose duration is outside MIN_SPAN_MS..MAX_SPAN_MS are skipped.
    The firmware applies the same rule, so it never predicts from a window with an unstable packet rate.
    """
    amp = np.asarray(amp)
    feats = []
    for s in range(0, len(amp) - win + 1, hop):
        if ts is not None and not MIN_SPAN_MS <= ts[s + win - 1] - ts[s] <= MAX_SPAN_MS:
            continue
        feats.append(window_features(amp[s:s + win], rssi[s:s + win]))
    return np.array(feats).reshape(-1, NFEAT)

def parse_csi_line(line):
    """Parse 'CSI,ts_ms,rssi,n,a0,...,a{n-1}'.

    Returns (ts_ms, rssi, uint8 array) or None if the line is not a valid CSI line.
    """
    line = line.strip()
    if not line.startswith("CSI,"):
        return None
    parts = line.split(",")
    try:
        ts = int(parts[1])
        rssi = int(parts[2])
        n = int(parts[3])
        vals = parts[4:]
        if len(vals) != n or n == 0:
            return None
        amp = np.array([int(v) for v in vals], dtype=np.uint8)
    except (ValueError, IndexError, OverflowError):
        return None
    return ts, rssi, amp
