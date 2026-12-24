# tools

Python tools for recording CSI data, training the model and watching the signal live.
Setup: `uv sync` (Python 3.13). Full instructions are in the [main README](../README.md).

| File | What it does |
| --- | --- |
| `collect.py` | Record one labelled session from the ESP32 into a CSV (`--label`, `--out`, `--note`) |
| `train.py` | Train the small neural network and write `model_weights.h` for the firmware |
| `evaluate_sessions.py` | Leave-one-session-out accuracy: the honest score |
| `live_plot.py` | Live charts (`--mode collect` raw signal, `--mode predict` the board's decisions) |
| `csi_common.py` | Feature code shared by the tools. Must match `csi_features.c` in the firmware |
