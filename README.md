# ESP32 Wi-Fi CSI Presence Detector and People Counter

> **Research prototype.** This is an experiment, not a product. It works as a demonstration of the full pipeline
> (record, train, run on the board) but the accuracy is limited, especially for counting. Please read
> [Results and limitations](#results-and-limitations) before relying on it.

A single ESP32 listens to the Wi-Fi channel it already shares with a router (or phone hotspot). When people move,
the radio channel changes slightly. The board reads this **Channel State Information (CSI)**, turns a window of it
into a few numbers, and a tiny neural network that runs **on the ESP32 itself** says whether the room is empty,
someone is sitting still, someone is walking, or (experimentally) how many people are present.
No camera, no microphone, no extra hardware.

```
router / phone ──ping 50 Hz──► ESP32 ──CSI──► 9 motion features ──► tiny neural network ──► label + LED
                                  │                                          ▲
                                  └─ raw CSI over USB ─► tools/ (Python) ─► train ─► model_weights.h
```

## What is in this repository

| Part | Where | What |
| --- | --- | --- |
| Firmware | [`esp-wifi-csi-detector-firmware/`](esp-wifi-csi-detector-firmware) | PlatformIO + Arduino. Connects to Wi-Fi, pings the router, captures CSI, extracts features in C, runs the network |
| Python tools | [`tools/`](tools) | Record labelled data, train the network, evaluate honestly, live charts |
| Tests | [`tests/`](tests) | Check that the C feature code gives the same numbers as the Python code |
| Tutorial | [`esp-wifi-csi-detector-firmware/docs/`](esp-wifi-csi-detector-firmware/docs) | Step by step "build it from scratch" guide for the first version |

**How it works, in short**
1. The ESP32 joins Wi-Fi and pings the gateway 50 times a second so that packets keep arriving.
2. For each packet it reads CSI and keeps the **amplitude** of each subcarrier (about 53 usable ones).
3. Every 200 packets (4 s, a new window every 1 s) it computes **9 features**: how much the signal varies in time and
   across subcarriers, how fast it changes, how busy the busiest moments are, and so on. Packets are first
   normalised to remove gain noise, and unused subcarriers are ignored.
4. A network with 9 inputs, 16 hidden ReLU units and one output per class (trained on a PC with scikit-learn,
   exported to a C header) classifies the window. The answer is smoothed over time.
5. The board prints `PRED,<ms>,<label>,<confidence>,<features...>` and lights an LED when the room is not empty.

## Hardware

- An ESP32 development board (tested as PlatformIO `esp32dev`; LED on GPIO 2).
- A **2.4 GHz** Wi-Fi network: a router, a phone hotspot, or (recommended) a second ESP32 acting as a fixed-channel access point.
- A computer with USB for recording and training.

## Quick start

### 1. Prerequisites
- [PlatformIO](https://platformio.org/) (VS Code extension or CLI)
- [uv](https://docs.astral.sh/uv/) and Python 3.13 (for `tools/`)
- Optional: `gcc` (MinGW/WSL on Windows) for the C-vs-Python test

### 2. Configure Wi-Fi
```
cd esp-wifi-csi-detector-firmware/include
cp secrets.example.h secrets.h      # Windows cmd: copy secrets.example.h secrets.h
# then edit secrets.h: your 2.4 GHz network name and password
```
`secrets.h` is git-ignored, so your password is never committed. Other options (ping rate, LED pin, smoothing,
mode) are in `include/config.h`.

### 3. Record data (firmware in RECORD mode)
Set `#define CSI_MODE_INFER 0` in `include/config.h`, then flash:
```
cd esp-wifi-csi-detector-firmware
pio run -t upload
```
Close any serial monitor (a COM port can be open in only one program), then record one session per command:
```
cd tools
uv sync
uv run collect.py --port COM9 --label empty   --seconds 120 --out data --note "room empty, evening"
uv run collect.py --port COM9 --label walking --seconds 120 --out data --note "one person walking"
```
The label is the text before `__` in the file name. Use any labels you like (`empty`, `still`, `walking`, or
`p0`, `p1`, `p2` for counting). **Record many varied sessions**, not one long one (see [Data tips](#data-tips)).
`collect.py` warns you if the packet rate was far from 50/s: delete and re-record such a session.

To watch the signal while recording, in another run: `uv run live_plot.py --port COM9 --mode collect`.
(Stop `collect.py` first: one program per port.)

### 4. Evaluate honestly, then train
```
uv run evaluate_sessions.py --data data      # leave-one-session-out accuracy + confusion matrix
uv run train.py --data data                  # writes include/model_weights.h for the firmware
```
Merge classes without renaming files if neighbouring ones blur: `--merge "p2=p2plus,p3plus=p2plus"`.

### 5. Run the model on the board
Set `#define CSI_MODE_INFER 1`, then:
```
cd esp-wifi-csi-detector-firmware
pio run -t upload -t monitor
```
You get one line per second (first one after about 4 s):
```
PRED,123456,walking,91,0.88,3.14,...
SKIP,125456,unstable_packet_rate,6800      <- window skipped because the packet rate was off
```
Live view: `uv run live_plot.py --port COM9 --mode predict`.

### 6. (Optional) Check the C code against Python
```
cd tests
gcc -O1 -Wall -I ../esp-wifi-csi-detector-firmware/include host_test.c ../esp-wifi-csi-detector-firmware/src/csi_features.c -lm -o host_test
cd ../tools
uv run python ../tests/compare.py data/<one recording>.csv      # must print OK
```

## Data tips

- **Sessions, not minutes.** Each CSV is one session and accuracy is measured on whole sessions the model never saw.
  Record each class at least 4 times (8+ is better), varying what people do, who they are, and the time of day.
- **Fix the setup.** Do not move the ESP32, the router/transmitter or the furniture between recordings, and do not
  change the Wi-Fi channel. A different position is a different "room" for the model.
- **Keep the packet rate near 50/s.** An unstable source (phone hotspots are often unstable) makes windows cover
  different durations. The tools and the board skip windows outside 3 to 5 seconds.
- **Do not mix counts in one session.** If a third person walked by during a "two people" session, delete that file.
- Keep a note per session (`--note`) so you can explain odd results later.

## Results and limitations

Measured on the author's own recordings: one room, one ESP32, a phone hotspot as the transmitter.
**These numbers describe this setup only. They are not a benchmark.**

| Task | Test | Result | Comment |
| --- | --- | --- | --- |
| Presence / activity (empty, still, walking, +1 extra class) | Last 30 % of each session (same sessions as training) | about 79 % | Optimistic: windows come from the same sessions the model trained on |
| People count (0, 1, 2) | Leave-one-session-out | about 45 % (chance is 33 %) | 12 sessions, unstable hotspot. One person was the class most often missed live |
| Present or not (0 versus 1 or more) | Leave-one-session-out | about 70 to 73 % | Empty-room sessions were often judged occupied |

What this means:
- The pipeline works end to end, and C features match the Python ones (relative difference about 4e-6).
- **People counting is not reliable** with one ESP32 link and these data. One person sits between "nobody" and
  "two people" in the signal, and session-to-session changes (RSSI, packet rate, who walked how) were larger than
  the differences between counts. More and better-controlled data and a steadier transmitter are needed.
- The model only works for the room and the ESP32/transmitter positions it was trained in. Pets, fans and moving
  curtains can look like people. A person sitting very still barely changes the signal.
- Amplitude only. Phase is not used.

## Privacy and ethics

CSI can reveal whether people are present and how they move, without a camera. Treat it as sensing personal
information: only use it where everyone affected knows and agrees, do not use it to monitor people covertly, and
do not publish recordings of other people without their consent (recordings in `tools/data*/` are git-ignored).
This project is for research and education.

## Ideas and next steps

- Use a second ESP32 as a fixed-channel SoftAP (or ESP-NOW) as a steady 50 to 100 Hz transmitter instead of a phone.
- Time-based windows instead of packet-count windows, or resampling to a fixed rate.
- More data across rooms and days, and a proper cross-room evaluation.
- Phase information, HT40 / more subcarriers, or two receivers for counting.
- Other models (small CNN or LSTM with TensorFlow Lite Micro) compared against this 9-feature MLP.
- Material or object sensing with a fixed transmitter and receiver (very experimental and untested here).

## Troubleshooting

| Symptom | Fix |
| --- | --- |
| `collect.py` saves 0 packets | Close the serial monitor; check `--baud 921600`; firmware must be in RECORD mode (`CSI_MODE_INFER 0`) |
| Port busy / access denied | Another program holds the COM port (monitor, `live_plot.py`, `collect.py`) |
| No `PRED` lines | Firmware is still in RECORD mode, or Wi-Fi did not connect (check the `[WIFI]` log lines and `secrets.h`) |
| Many `SKIP ... unstable_packet_rate` lines | The transmitter is not delivering about 50 packets/s. Use a steadier source or move closer |
| Build error `model_weights.h was trained with different window settings` | `WIN`/`HOP`/feature count differ between Python and C. Make them match, then retrain |
| Build error about `secrets.h` | Copy `include/secrets.example.h` to `include/secrets.h` |
| Labels wrong or jumpy | Too little or too similar data. Record more varied sessions, retrain, reflash |

## Contributing

Results from other rooms and setups are as valuable as code. See [CONTRIBUTING.md](CONTRIBUTING.md).

## Citation

If this helps your research, please cite it with [CITATION.cff](CITATION.cff) (GitHub shows a "Cite this repository" button).

## License

[MIT](LICENSE) © 2026 Herin Patel

## Acknowledgements

Built on the ESP32 Wi-Fi CSI support in ESP-IDF and the Arduino-ESP32 core. See also Espressif's
[esp-csi](https://github.com/espressif/esp-csi) project for the official CSI examples.
