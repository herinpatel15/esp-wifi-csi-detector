"""Leave-one-session-out check: train on all recordings except one, test on the one left out.

Every CSV file is one session. This is the honest accuracy: the model never saw the session it is tested on.
"""
import argparse
import os
import re

import numpy as np
from sklearn.metrics import confusion_matrix
from sklearn.neural_network import MLPClassifier

from csi_common import windows_features
from train import load_recordings, parse_merge, HIDDEN


def count_of(label):
    """'p2' -> 2, 'p2plus' -> 2, 'p3plus' -> 3, anything else -> None."""
    m = re.match(r"^p(\d+)", label)
    return int(m.group(1)) if m else None


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--data", default="data")
    ap.add_argument("--merge", default="", help="merge classes, e.g. p2=p2plus,p3plus=p2plus")
    args = ap.parse_args()

    recs = load_recordings(args.data, parse_merge(args.merge))
    sessions = []
    for label, path, amp, rssi, ts in recs:
        F = windows_features(amp, rssi, ts=ts)
        name = os.path.basename(path)
        dur = (ts[-1] - ts[0]) / 1000.0
        print(f"{name:36s} {len(ts) / dur:5.1f} packets/s, {len(F)} usable windows")
        if len(F):
            sessions.append((label, name, F))
    print()
    classes = sorted({s[0] for s in sessions})
    if len(sessions) < 3 or len(classes) < 2:
        raise SystemExit("Need several sessions of at least 2 classes.")

    y_true, y_pred = [], []
    for i, (label, name, F) in enumerate(sessions):
        train = [s for j, s in enumerate(sessions) if j != i]
        if label not in {s[0] for s in train}:
            print(f"skip {name}: it is the only session of '{label}'")
            continue
        X = np.vstack([s[2] for s in train])
        y = np.concatenate([[s[0]] * len(s[2]) for s in train])
        mean, std = X.mean(axis=0), X.std(axis=0) + 1e-6
        clf = MLPClassifier(hidden_layer_sizes=(HIDDEN,), alpha=1e-3, max_iter=3000, random_state=0)
        clf.fit((X - mean) / std, y)
        pred = clf.predict((F - mean) / std)
        print(f"{name:40s} true={label:8s} correct windows: {(pred == label).mean():.0%}")
        y_true += [label] * len(F)
        y_pred += list(pred)

    y_true, y_pred = np.array(y_true), np.array(y_pred)
    print("\nconfusion matrix over left-out sessions (rows = true, cols = predicted):")
    print(classes)
    print(confusion_matrix(y_true, y_pred, labels=classes))
    print("\nrecall per class:")
    for c in classes:
        print(f"  {c:8s} {np.mean(y_pred[y_true == c] == c):.0%}")
    print(f"\noverall window accuracy: {np.mean(y_true == y_pred):.1%}")

    t, p = [count_of(x) for x in y_true], [count_of(x) for x in y_pred]
    if None not in t and None not in p:
        print(f"within +/-1 person:      {np.mean(np.abs(np.array(t) - np.array(p)) <= 1):.1%}")


if __name__ == "__main__":
    main()
