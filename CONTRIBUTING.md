# Contributing

Thanks for your interest. This is a **research prototype**, so the most useful contributions are
experiments, honest results and bug reports, not just new features.

## Ways to help
- **Report results.** Tried it in another room, with another router or another ESP32 board? Open an issue with
  your setup, the packet rate you saw, and the `evaluate_sessions.py` confusion matrix.
- **Fix bugs** in the tools, the C features, or the docs.
- **Try ideas** listed under "Ideas and next steps" in the README (stable SoftAP transmitter, better features,
  other models). Please include numbers measured the honest way (see below).

## Ground rules
1. **Python and C features must stay identical.** If you change `window_features()` in `tools/csi_common.py`,
   change `csi_extract_features()` in `esp-wifi-csi-detector-firmware/src/csi_features.c` in the same pull request,
   then run the check below. A silent mismatch makes the board predict garbage.
2. **Report session-level accuracy.** Use `tools/evaluate_sessions.py` (leave-one-session-out). A random or
   same-session split is too optimistic and will be questioned in review.
3. **Never commit secrets or personal data.** `include/secrets.h` and recordings in `tools/data*/` are git-ignored.
   Do not add recordings of people unless they agreed and nothing identifies them.
4. **Keep changes small and explain why.** One topic per pull request.

## Checks to run before a pull request
```
# C features vs Python features (must print OK for every recording)
cd tests
gcc -O1 -Wall -I ../esp-wifi-csi-detector-firmware/include host_test.c ../esp-wifi-csi-detector-firmware/src/csi_features.c -lm -o host_test
cd ../tools
uv run python ../tests/compare.py data/<one of your recordings>.csv

# firmware builds
cd ../esp-wifi-csi-detector-firmware
pio run
```

## Development setup
See "Quick start" in the [README](README.md). Python 3.13 with [uv](https://docs.astral.sh/uv/) for `tools/`,
[PlatformIO](https://platformio.org/) for the firmware.

## License
By contributing you agree that your contribution is released under the [MIT License](LICENSE).
