# Christmas Tree Water Alarm

A Christmas tree water alarm. A float switch sits in the tree stand; when the water drops, a tiny ESP32-C3 shows **LOW!** on its OLED and sends a push notification to your phone through [ntfy](https://ntfy.sh). No account, no server, no app to write.

![Tree Water build: ESP32-C3 OLED board and float switch in a 3D-printed stand](docs/build.jpg)

## Parts

| Part | Notes |
|---|---|
| ESP32-C3 SuperMini with 0.42" OLED (72×40) | The version with the screen built on. OLED is on SDA=GPIO5, SCL=GPIO6. |
| Stainless float switch, 2-wire | [This one on Amazon](https://www.amazon.com/dp/B01M0I603M). Any normally-open/closed reed float works. |
| 3D-printed stand | [`hardware/float-sensor-stand.stl`](hardware/float-sensor-stand.stl), holds the float upright in the stand (about 54 × 62 × 89 mm). |
| USB-C cable + 5 V wall adapter | Keep the board out of the water; only the float gets wet. |

## Wiring

| Float wire | ESP32-C3 |
|---|---|
| Either wire | **GPIO 3** |
| The other wire | **GND** |

Polarity doesn't matter. The firmware uses the internal pull-up, so no resistor is needed.

Set the float so it trips about an inch above the bottom of the trunk: you get warned before the cut end dries out and seals over.

## Setup

1. Install [PlatformIO](https://platformio.org/install/cli).
2. Copy `src/secrets.example.h` to `src/secrets.h` and fill in:
   - your WiFi name and password (2.4 GHz)
   - an ntfy topic name. **Make it random and hard to guess**: anyone who knows it can read and post to it. Something like `tree-water-` plus a few random characters.
3. Plug in the board and flash it:
   ```bash
   pio run -t upload
   ```
4. On your phone, install the **ntfy** app (iOS / Android), tap **+**, and subscribe to your topic. Anyone else in the house can subscribe to the same topic.

Within a few seconds of booting you should get **"Tree monitor online"**.

## What it does

- **Screen:** `OK`, or a flashing inverted `LOW!`. A countdown appears in the corner as soon as the switch changes; the state only flips after it has held for 30 s, so pouring water doesn't set it off. `!wifi` shows if WiFi drops.
- **Blue LED** blinks while the water is low.
- **Notifications:**
  - *Tree needs water* (high priority) when it goes low
  - *Tree STILL needs water* every 4 hours until it's filled
  - *Tree watered* (low priority) when it's back up
  - *Tree monitor online* at boot
  - a silent daily heartbeat; if it stops, the board is off or offline

You don't need to be on the same network as the board to get alerts: they go through ntfy.sh like any other push notification.

## Testing

Put the float in a glass of water, then lower the level (or bridge GPIO 3 to GND for 30+ seconds). The screen should count down, switch to `LOW!`, and your phone should buzz. If it does the opposite, flip the float over on its stem, or change `CLOSED_MEANS_DRY` in `src/main.cpp`.

## Tweaks

All in `src/main.cpp`:

| Constant | Default | |
|---|---|---|
| `PIN_FLOAT` | `3` | GPIO the float is on |
| `CLOSED_MEANS_DRY` | `true` | flip if your float is mounted the other way |
| `DEBOUNCE_MS` | 30 s | how long a change must hold |
| `NAG_MS` | 4 h | repeat alert while low |
| `HEARTBEAT_MS` | 24 h | silent "still alive" ping |

The WiFi transmit power is turned down to 8.5 dBm because many C3 SuperMini boards are unreliable at full power.

## License

MIT
