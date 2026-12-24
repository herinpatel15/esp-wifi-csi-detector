import glob
import numpy as np
from csi_common import windows_features

for path in sorted(glob.glob("data/*.csv")):
    arr = np.loadtxt(path, delimiter=",", skiprows=1, ndmin=2)
    F = windows_features(arr[:, 2:], arr[:, 1])
    print(path, "windows:", len(F), "mean_absdiff:", F[:, 2].mean().round(2))