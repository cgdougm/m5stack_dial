# m5stack_dial — kitchen-style timer for the M5Dial

A single-purpose desk timer built on the [M5Stack M5Dial](https://docs.m5stack.com/en/core/M5Dial).
Twist the bezel to set 1–60 minutes, press to start, watch a randomized
color field warm from cyan to red as the clock runs down.

![Five seconds left, palette warm](docs/images/timer.jpg)

## What it does

- **Idle** — shows the current time of day (NTP-synced, falls back to the
  on-board BM8563 RTC when offline).
- **Set** — rotating the encoder (1 detent = 1 minute, clamped 1–60) jumps
  to the setting screen with a big cyan number.
- **Run** — pressing the encoder starts the countdown. A 4×4 grid of
  randomized color tiles redraws every second; hue interpolates from cyan
  (full time) toward red (zero) so the whole display warms as time runs
  out. A black center disk keeps the `MM:SS` readout legible.
- **Alarm** — at `00:00` the display flashes red and the buzzer pulses
  until you press the encoder to dismiss.
- Pressing the encoder mid-countdown cancels back to the clock.

## Hardware

- M5Stack M5Dial (ESP32-S3, 240×240 round GC9A01 LCD with capacitive
  touch, rotary encoder, BM8563 RTC, piezo buzzer).
- USB-C **data** cable (charge-only cables won't enumerate).

> Note on "haptic": the M5Dial has a piezo buzzer, **not** a true
> vibration motor, so the haptic feedback is audible/tactile-in-hand
> rather than desk-shaking. If you want real vibration, wire a coin-cell
> motor to a Grove pin and drive it from `haptic()`.

## Build & flash

This is a [PlatformIO](https://platformio.org/) project. Easiest path on
Windows is the **PlatformIO IDE** extension for VS Code:

1. Install VS Code, then the *PlatformIO IDE* extension.
2. `File → Open Folder → m5stack_dial`.
3. Plug in the M5Dial via USB-C.
4. Click the → (Upload) button in the PlatformIO toolbar, then 🔌
   (Monitor) to see serial output.

Or from the command line once `pio` is on PATH:

```sh
pio run -t upload
pio device monitor
```

## Configuration

### WiFi credentials

`include/secrets.h` holds your SSID and password and is **gitignored**.
Copy the template if starting fresh:

```sh
cp include/secrets.h.example include/secrets.h
# then edit secrets.h
```

### Timezone

The default in `src/main.cpp` is US Pacific:

```c
#define LOCAL_TZ  "PST8PDT,M3.2.0,M11.1.0"
```

A few common alternatives are listed in the same comment block. Use any
[POSIX TZ string](https://www.gnu.org/software/libc/manual/html_node/TZ-Variable.html).

## Project layout

```
m5stack_dial/
├── platformio.ini         # board, framework, lib_deps
├── include/
│   ├── secrets.h          # real WiFi creds (gitignored)
│   └── secrets.h.example  # template
├── src/
│   └── main.cpp           # state machine + drawing + WiFi/NTP
└── docs/images/
    └── timer.jpg
```

## Controls

| Action                    | Idle              | Setting        | Running     | Alarm     |
|---------------------------|-------------------|----------------|-------------|-----------|
| Rotate encoder            | enter Setting     | adjust minutes | (no effect) | (no effect) |
| Press encoder             | (no effect)       | start timer    | cancel      | dismiss   |
