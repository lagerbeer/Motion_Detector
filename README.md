# ESP32-C3 Motion Sensor

Wi-Fi motion sensor built from an **HC-SR501 PIR module** and an **ESP32-C3**. It has a built-in web dashboard, a sensitivity filter to stop false triggers, and automatic **Home Assistant** setup over MQTT.

<p>
  <img src="docs/dashboard.png" alt="Dashboard page showing motion state, counters, sensitivity and connection status" width="420">
  <img src="docs/sensitivity.png" alt="Settings page: motion sensitivity slider, custom filter values and start-up delay" width="420">
</p>

## Features

- **Live dashboard** at `http://<device-ip>/`:
  - current motion state and a list of recent motion
  - motion counts for today and in total
  - filtered false triggers, the current sensitivity level, and the sensor's raw output
  - Wi-Fi signal, uptime, free memory and MQTT status
- **Software sensitivity** from 1 to 10 (or custom values), to ignore false triggers. See [Sensitivity](#sensitivity).
- **Start-up delay** that ignores the sensor while it settles after power-up.
- **Home Assistant** finds the sensor by itself through MQTT discovery. See [Home Assistant](#home-assistant).
- **Settings page** for the device name, motion hold time, MQTT, an optional web login, and export or import of settings as a file.
- **Firmware updates over Wi-Fi** from the Firmware Update page.
- **Wi-Fi setup portal** on first boot, so no Wi-Fi details are stored in the code.
- **Self-recovery:** the device restarts if Wi-Fi or MQTT stays down for 5 minutes. At start-up it keeps retrying the saved network for 5 minutes. If that fails, it opens the setup network for 2 minutes, then restarts and tries again.
- **Status LED:** on while motion is detected, slow blink while Wi-Fi is down.

## Hardware

| HC-SR501 pin | ESP32-C3 pin | Notes |
|---|---|---|
| VCC | **5V** | The module needs 4.5–20 V. On 3.3V it false-triggers a lot. |
| OUT | GPIO4 | The output signal is 3.3 V, so it is safe for the ESP32. |
| GND | GND | |

The status LED is GPIO8, which is the onboard LED on most ESP32-C3 boards. You can change it in `src/main.cpp`.

### Tips to reduce false triggers

1. **Power the module from 5V**, not 3.3V.
2. Keep the PIR module a few centimetres away from the ESP32's antenna. Wi-Fi bursts can trigger it.
3. Turn the module's **Sx** knob (sensitivity) counter-clockwise to shorten its range. Its **Tx** knob sets how long the output stays on after each trigger.
4. Point it away from heaters, air vents, windows with direct sun, and curtains that move.
5. Then fine-tune with the software sensitivity setting below.

## Sensitivity

The module's own knob sets how sensitive the sensor is. The software setting decides which of the module's triggers count as motion. Every trigger that doesn't count is added to **Filtered false triggers** on the dashboard.

| Level | A trigger counts if the output stays on for | Motion starts after |
|---|---|---|
| 10 | any length (no filtering) | 1 trigger |
| 9 | 0.1 s | 1 trigger |
| 8 | 0.25 s | 1 trigger |
| 7 | 0.5 s | 1 trigger |
| 6 | 1 s | 1 trigger |
| 5 | 0.5 s | 2 triggers within 30 s |
| 4 | 0.5 s | 2 triggers within 15 s |
| 3 | 0.5 s | 3 triggers within 20 s |
| 2 | 1 s | 3 triggers within 30 s |
| 1 | 1 s | 4 triggers within 30 s |

- **Levels 6–9** ignore short electrical glitches.
- **Levels 1–5** ignore a single random trigger, because real movement usually trips the sensor several times in a row.
- **Custom** lets you enter your own values.

**How to tune it:** start at 10 and lower the level until the filtered count goes up while real motion is still detected. You can change the level on the Settings page or with the Home Assistant slider. Levels 1–5 add a few seconds of delay before motion is reported, because the sensor has to trigger several times first.

**Start-up delay:** for the first 60 seconds after power-up the sensor is ignored, because the HC-SR501 fires randomly while it settles. You can change this on the Settings page.

## First-time setup

1. Flash the firmware (see [Building](#building)).
2. Connect your phone or laptop to the Wi-Fi network **`MotionSensor-Setup-XXXX`** (password `motionsetup`).
3. In the page that opens, choose your Wi-Fi network. You can also enter the MQTT broker details there.
4. The device restarts and joins your network. Open `http://<device-name>-xxxxxx.local/` or its IP address.

To start over, use **Factory reset** on the Settings page. It erases the Wi-Fi details and all settings, then opens the setup network again.

## Home Assistant

Enter your MQTT broker on the Settings page. With the Mosquitto add-on, that's the Home Assistant IP and port 1883. The device then appears in Home Assistant by itself.

| Entity | Type |
|---|---|
| Motion | binary sensor (`motion`) |
| Sensitivity | number slider, 1–10, sets the filter level |
| Motion Count / Motion Count Today | sensors |
| Filtered Triggers Today | diagnostic sensor |
| Wi-Fi Signal, Uptime | diagnostic sensors |
| Restart | button |

The Home Assistant identity is fixed the first time the device starts, so renaming it later keeps the same entities and automations. To change it on purpose, edit **MQTT ID** on the Settings page. Home Assistant then sees a new device and the old one is removed. A factory reset clears it.

MQTT topics start with `motion-sensor-xxxxxx/`. For example, `<slug>/motion/state` is `ON` or `OFF`, and `<slug>/status` is `online` or `offline` (set as the MQTT last will).

## Web API

| Method | Path | Purpose |
|---|---|---|
| GET | `/api/status` | live state, counters, filter level, raw sensor output |
| GET | `/api/history` | time since each of the last 20 motion events |
| GET / POST | `/api/settings` | read or change settings (JSON) |
| GET | `/api/settings/export` | download all settings, passwords included |
| POST | `/api/settings/import` | restore settings from an exported file |
| POST | `/api/restart` | restart the device |
| POST | `/api/reset-wifi` | factory reset |
| POST | `/update` | upload new firmware (multipart, field `firmware`) |

If a web login is set, the settings, update, restart and reset endpoints all need it. For example, this sets the sensitivity to 4:

```sh
curl -X POST -H "Content-Type: application/json" -d '{"sensLevel":4}' http://<device-ip>/api/settings
```

## Building

This is a [PlatformIO](https://platformio.org/) project for the `esp32-c3-devkitm-1` board with the Arduino framework.

```sh
pio run                      # build
pio run -t upload            # flash over USB
pio device monitor           # serial log at 115200 baud
```

To update over Wi-Fi afterwards, upload `.pio/build/esp32-c3-devkitm-1/firmware.bin` on the **Firmware Update** page, or run:

```sh
curl -F "firmware=@.pio/build/esp32-c3-devkitm-1/firmware.bin" http://<device-ip>/update
```

## Project layout

| File | Contents |
|---|---|
| `src/main.cpp` | sensor handling and false-trigger filter, MQTT and Home Assistant discovery, web server, Wi-Fi setup, watchdog |
| `src/settings.cpp` | saving and loading settings on the device, sensitivity presets, factory reset |
| `include/settings.h` | the settings struct and the table of sensitivity levels |
| `include/web_pages.h` | HTML, CSS and JS for the dashboard, settings and update pages |
| `docs/` | README screenshots |

## License

[MIT](LICENSE) © 2026 lagerbeer
