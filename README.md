# LFO

A Brain module LFO (low-frequency oscillator) application built with the [brain-sdk](https://github.com/shmoergh/brain-sdk).

## Features

- **Waveforms**: sine, triangle, sawtooth, square, stepped random, smooth random (knob 1; LEDs 1–6 indicate selection)
- **Rate**: 20 Hz–2 kHz, exponential (knob 2)
- **Amplitude**: 0–100% (knob 3)
- **CV modulation**: CV In A modulates rate (−5 to +5 V); CV In B modulates amplitude
- **Clock sync**: Pulse In locks LFO rate to an external clock (logic-level trigger)
- **Outputs**: CV Out A bipolar −5 to +5 V; CV Out B unipolar 0–10 V
- **Pulse Out**: +5 V pulse on each zero crossing of the bipolar output

## Build

**Raspberry Pi Pico (RP2040):**

```bash
mkdir build && cd build
cmake ..
make
```

**Raspberry Pi Pico 2 (RP2350):**  
Edit `CMakeLists.txt` and set `PICO_BOARD` to `pico2` and `PICO_PLATFORM` to `rp2350-arm-s`, then run the same build steps.

## Flash

Hold BOOTSEL while connecting the Pico, then copy `build/lfo.uf2` to the mounted drive.

## Development

brain-sdk is included as a git submodule. To update it:

```bash
./update-sdk.sh
# or manually:
cd brain-sdk && git pull origin main && cd ..
git add brain-sdk && git commit -m "Update brain-sdk"
```
