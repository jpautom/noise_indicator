# M5Stack Core2 — Classroom Noise Traffic Light (`Semáforo de Ruido`)

Standalone, battery-optimized classroom noise level indicator for **M5Stack Core2** (v1.0, v1.1, and v1.3 supported automatically via **M5Unified**) built with **ESP-IDF v5.x (C++17)**.

## Features

- **High-Visibility Dual UI** (tap anywhere on the screen to switch):
  - **Full-Screen Color Flood (`Flood`, default)**: High-saturation Green / Amber / Red fill across the entire 320×240 IPS display, oversized live dB readout, threshold bar, and a gentle border + backlight pulse in the Red zone.
  - **Classic 3-Light (`Semáforo`)**: Vertical 3-lamp traffic light housing with live dBA readout and threshold bar on a dark background.
- **IEC 61672-1 A-Weighting Acoustic Pipeline**:
  - 16 kHz PDM sampling (800-sample / 50 ms ping-pong DMA frames) on Core 1.
  - 3-biquad float32 IIR A-weighting filter matching IEC 61672-1 within `±0.10 dB` from `31.5 Hz` to `6.3 kHz` (blocks DC offset & HVAC rumble while emphasizing classroom speech).
  - Asymmetric smoothing (`alpha_up = 0.25`, `alpha_down = 0.12`) with user calibration offset (`-15` to `+15 dB`).
- **Balanced Anti-Flicker State Machine**:
  - Ignores brief impulses/claps (`< 0.6 s`).
  - Escalates after `1.2 s` of sustained noise (`0.6 s` for loud shouting ≥ `Red + 8 dB`).
  - Holds Yellow/Red for at least `2.5 s` and requires `1.5 s` below `threshold - 3 dB` to step down.
  - Optional gentle two-tone chime on Red entry with a `15 s` cooldown; the microphone pauses cleanly during chime playback to share the I2S0 bus and prevent self-triggering.
- **Presets & NVS Persistence**:
  | Preset | Default Yellow | Default Red |
  | :--- | :---: | :---: |
  | `Silencio` | 48 dB | 58 dB |
  | `Bajo` (default) | 58 dB | 68 dB |
  | `Grupo` | 68 dB | 78 dB |

  Global `Sensib.` fine-tuning (`-10` to `+10 dB`, step `2 dB`, where positive values increase sensitivity by lowering thresholds) and all settings are persisted in NVS flash.
- **Battery Optimization**:
  - 80 MHz CPU, Wi-Fi & Bluetooth disabled, IMU/RTC disabled, power LED off.
  - Adaptive backlight: dims in Green (~30% on battery / ~65% on USB-C), brightens in Yellow (~75% / ~90%), and pulses in Red (70–100%).
  - Battery `%`, charging bolt icon, low-battery warning (`< 15%`), and configurable quiet auto-power-off (`Reposo`: `Off`, `15m`, `30m`, `60m`) with a cancellable 5-second `Apagando...` countdown.

---

## Controls

| Input | Action |
| :--- | :--- |
| **Tap main screen** | Toggle `Flood` ↔ `Semáforo` view |
| **Btn A** | Cycle preset (`Silencio` → `Bajo` → `Grupo`) |
| **Btn B (short press)** | Mute / unmute Red-zone chime |
| **Btn B (hold ≥ 1.5 s)** | Lock / unlock controls (`Bloqueado` / `Libre`) |
| **Btn C** | Open / close `Ajustes` settings menu |

---

## Flash from a Web Browser (No Toolchain Required)

Pre-built ESP32 binaries and a Web Serial flasher page (powered by **ESP Web Tools**) live in `docs/`:

- **Via GitHub Pages (recommended)**: Push this repository to GitHub and enable **Settings → Pages → Source: Deploy from a branch (`main`, `/docs`)**, then open `https://<your-user>.github.io/noise_indicator/` in **Google Chrome, Microsoft Edge, or Opera**.
- **Locally on your computer**: Web Serial requires HTTPS or `localhost`, so serve `docs/` with any static HTTP server and open `http://localhost:8000` in Chrome/Edge:
  ```bash
  python3 -m http.server 8000 --directory docs
  ```
- **Direct `esptool.py` single-file flash**:
  ```bash
  esptool.py --chip esp32 --baud 460800 write_flash 0x0 docs/firmware/noise_indicator_merged.bin
  ```

To rebuild the binaries and refresh `docs/firmware/` using Docker (no local ESP-IDF install needed):

```bash
./scripts/build_web_flasher.sh
```

---

## Build, Flash & Monitor (ESP-IDF v5.x)

### Prerequisites
- [ESP-IDF v5.1+](https://docs.espressif.com/projects/esp-idf/en/latest/esp32/get-started/) installed and exported in your shell (`. $HOME/esp/esp-idf/export.sh`).
- M5Stack Core2 connected over USB-C.

### Commands

```bash
# 1. Select ESP32 target (first time only — applies sdkconfig.defaults)
idf.py set-target esp32

# 2. Build (automatically fetches m5stack/m5unified from Espressif Component Registry)
idf.py build

# 3. Flash and open serial monitor (replace PORT as needed, e.g. /dev/ttyUSB0 or /dev/cu.usbserial-*)
idf.py -p /dev/ttyUSB0 flash monitor
```

> Press `Ctrl+]` to exit the serial monitor.

---

## Calibration Guide

Because MEMS PDM microphone sensitivity varies slightly between units and room placement:

1. Place the Core2 next to a phone running a calibrated SPL meter app (set to **dBA, Slow/Fast**).
2. Press **Btn C** to open **`Ajustes`**.
3. Play steady speech or pink noise in the room and watch the live **`Vivo: XX dBA`** badge in the top-right corner of **`Ajustes`**.
4. Tap `+` / `-` on **`Calib.`** until the reading matches your reference SPL app.
5. Tap **`Guardar y salir (C)`** (or press **Btn C**) to save to NVS flash.

---

## Running Host-Side Verification Tests

Without an ESP32 toolchain, you can verify the A-weighting IIR filter stability/accuracy and run the C++17 unit tests natively on Linux/macOS:

```bash
# Verify IEC 61672-1 A-weighting pole stability & frequency response directly from main/a_weighting.cpp
python3 tests/verify_a_weighting.py

# Compile and run host unit tests (A-weighting DSP, state machine, presets, power manager, UI hit-tests)
mkdir -p tests/build
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Imain \
    tests/test_host.cpp \
    main/a_weighting.cpp \
    main/config_store.cpp \
    main/traffic_state.cpp \
    main/power_mgr.cpp \
    main/ui_renderer.cpp \
    main/audio_meter.cpp \
    -lm -o tests/build/test_host
./tests/build/test_host
```

---

## Project Structure

```text
noise_indicator/
├── CMakeLists.txt              # Top-level ESP-IDF project file
├── sdkconfig.defaults          # 80 MHz CPU, PSRAM, Wi-Fi/BT off, 1 kHz FreeRTOS tick
├── README.md                   # Build, calibration, and usage guide
├── main/
│   ├── CMakeLists.txt          # Registers firmware sources and ESP-IDF components
│   ├── idf_component.yml       # m5stack/m5unified component registry dependency
│   ├── main.cpp                # app_main(), input handling, 20 Hz UI/control loop
│   ├── config_store.hpp/.cpp   # Presets, settings struct, debounced NVS persistence
│   ├── a_weighting.hpp/.cpp    # 3-biquad IEC 61672-1 A-weighting filter & EMA dBA math
│   ├── audio_meter.hpp/.cpp    # Core 1 Audio Task (M5.Mic + safe M5.Speaker chime)
│   ├── traffic_state.hpp/.cpp  # Anti-flicker state machine (hold, hysteresis, cooldown)
│   ├── power_mgr.hpp/.cpp      # Battery telemetry, adaptive brightness, quiet auto-off
│   └── ui_renderer.hpp/.cpp    # Double-buffered Flood, Semáforo, and Ajustes views
└── tests/
    ├── verify_a_weighting.py   # IEC 61672-1 stability & frequency-response check
    └── test_host.cpp           # Native host C++17 unit test suite
```
