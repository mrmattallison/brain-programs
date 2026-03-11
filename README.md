# brain-programs

A collection of firmware applications for the Shmøergh Brain module, built on top of the shared `brain-sdk` submodule.

## Layout

- `brain-sdk/` – shared Brain SDK (git submodule)
- `lfo/` – LFO (low-frequency oscillator) app
  - `CMakeLists.txt`, `main.cpp`, `README.md`, `update-sdk.sh`

More apps can be added as additional top-level folders (e.g. `sequencer/`, `drum-machine/`).

## Building an app

Each app is built from within its own folder. For example, to build the `lfo` app for a Raspberry Pi Pico:

```bash
cd lfo
mkdir build && cd build
cmake ..
make
```

See each app's own `README.md` for details on supported boards and features.

