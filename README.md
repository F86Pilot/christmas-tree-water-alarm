# Christmas Tree Water Alarm

A float switch sits in the tree stand. When the water drops, the alarm lets you know.

![Build: ESP32-C3 OLED board and float switch in a 3D-printed stand](docs/build.jpg)

There are **two versions**:

1. **[WiFi alerts](#esp32-c3-supermini-version)**: sends a push notification to your phone through [ntfy](https://ntfy.sh), with no account, no server and no app to write. It runs on either board in the table below.
2. **[Offline buzzer](#offline-buzzer-version)**: no WiFi, no phone, nothing to set up. A $4 board beeps in the room until someone waters the tree. The easiest one to give away.

Boards for the WiFi version:

| | **M5StickC Plus** (WiFi setup from a phone) | **ESP32-C3 SuperMini** (cheapest) |
|---|---|---|
| WiFi setup | From a phone: it hosts its own setup network | WiFi details compiled into the firmware |
| Phone alerts | Makes its own random ntfy topic and shows a QR code to subscribe | You choose the topic in `secrets.h` |
| Local alarm | Built-in buzzer chirps while the water is low | OLED + blue LED |
| Buttons | Test alert, mute, show QR, reset WiFi | none |
| Float hookup | Plug-in jumper pins on the top header, no soldering | Solder to two pins |
| Cost | ~$20 | ~$4 |

## Parts (all versions)

| Part | Notes |
|---|---|
| Stainless float switch, 2-wire | [This one on Amazon](https://www.amazon.com/dp/B01M0I603M). Any reed float switch works. |
| 3D-printed stand | [`hardware/float-sensor-stand.stl`](hardware/float-sensor-stand.stl) holds the float upright in the tree stand (about 54 × 62 × 89 mm). |
| USB-C cable + 5 V wall adapter | Keep the board out of the water; only the float gets wet. |

Set the float so it trips about an inch above the bottom of the trunk, so you get warned before the cut end dries out and seals over.

---

## M5StickC Plus version

### Wiring

Use either connector; the firmware watches both:

| | Float wire 1 | Float wire 2 |
|---|---|---|
| **Top header** (easiest: push male jumper pins into the sockets) | **G26** | **GND** |
| **Grove port** (white 4-pin socket on the bottom) | **G32** | **GND** (black) |

Polarity doesn't matter. Don't use G0: if the float is closed at power-on, the stick boots into programming mode. G36 has no pull-up.

> **Unplug USB before wiring, and never let a wire touch 5V, 5V IN, BAT or 3V3 on the header.** The battery keeps those pins live even when the stick looks off. A brief short from 5V out to GND can permanently damage the stick's power circuitry, and that's how we lost one.

### Flash

```bash
pio run -e m5stick -t upload
```

No secrets file is needed. Every stick you flash gets its own setup network name and its own ntfy topic.

### First-time setup (what the recipient does)

1. Plug it in. The screen shows a QR code and **"join WiFi TreeAlarm-XXXX"**.
2. Scan the QR code with a phone camera, or join that network in WiFi settings. A setup page pops up.
3. Tap **Configure WiFi**, pick the home network, type the password, and save. The stick connects and shows **OK**.
4. Hold the **front (M5) button** for 1.5 s. A QR code for phone alerts appears. Install the free **ntfy** app, tap **+**, and subscribe to the name shown, or scan the code. Anyone in the house can subscribe.
5. Press the front button once to send a **test alert**.

### Buttons

| Button | Does |
|---|---|
| Front (M5), press | Water low: mute the buzzer for 1 hour. Otherwise: send a test alert |
| Front (M5), hold 1.5 s | Show the ntfy subscribe QR code (press again to close) |
| Side, hold 5 s | Forget WiFi and go back to setup (new house, new router) |

### Behavior

- **Screen:** green `OK`, or `LOW!` flashing red. A countdown appears in the corner while a change is being confirmed. `no wifi` and `BATTERY nn%` show when relevant.
- **Buzzer:** three beeps when the water goes low, then a chirp every 5 minutes until it's filled or muted. It works with no WiFi at all.
- **If the WiFi is down at boot**, it waits 3 minutes on the setup page, then runs offline (buzzer still works) and keeps retrying.
- **Unplugged:** sends a "Tree alarm unplugged" alert and keeps running on its small battery for a while.

---

## ESP32-C3 SuperMini version

Board: ESP32-C3 SuperMini with the 0.42" OLED (72×40) built on. OLED is on SDA=GPIO5, SCL=GPIO6.

### Wiring

| Float wire | ESP32-C3 |
|---|---|
| Either wire | **GPIO 3** |
| The other wire | **GND** (`G` / `GD`) |

### Setup

1. Copy `src/secrets.example.h` to `src/secrets.h` and fill in:
   - your WiFi name and password (2.4 GHz)
   - an ntfy topic name. **Make it random and hard to guess**, because anyone who knows it can read and post to it.
2. Flash it:
   ```bash
   pio run -e supermini -t upload
   ```
3. On your phone, install **ntfy**, tap **+**, and subscribe to your topic.

**Screen:** `OK`, or a flashing inverted `LOW!`, with WiFi signal bars in the corner (4 = strong, 1 = unreliable, about -82 to -76 dBm), a countdown (e.g. `24s`) while a change is being confirmed, and `!wifi` if WiFi drops. The **blue LED** blinks while the water is low.

The WiFi transmit power is set to 15 dBm, below the 19.5 dBm maximum, because many C3 SuperMini boards are unreliable at full power. If you have signal trouble, `TX_POWER` is at the top of `src/supermini/main.cpp`.

**If WiFi drops,** it retries every 30 seconds and reboots itself after 10 minutes offline. An alert that couldn't be sent is kept and sent as soon as WiFi is back.

---

## Offline buzzer version

The simplest build: an ESP32-C3 SuperMini, the float, and a $0.30 **active buzzer**. No WiFi, no phone, nothing to set up. Plug it into USB and it nags in the room.

| Part | ESP32-C3 |
|---|---|
| Float switch | **GPIO 3** and **GND** |
| Active buzzer, 2-pin (3 V, "active", not passive) | **+** (red / long leg) to **GPIO 4**, **−** to **GND** |
| *or* 3-pin buzzer module | VCC to **3V3**, GND to **GND**, I/O to **GPIO 4** |

```bash
pio run -e buzzer -t upload
```

- **At power-on:** one chirp, which means the buzzer works.
- **Water low (held 30 s):** 5 quick beeps right away, repeated **every 2 minutes for the first 10 minutes**, then **every 10 minutes** until it's filled. The OLED flashes `LOW!` and the blue LED blinks.
- **Refilled:** three chirps, then quiet.
- **BOOT button:** while low, mutes for 1 hour. Otherwise, sends a test beep.

If your buzzer module stays on when it should be quiet, it's a "low level trigger" module: set `BUZZER_ACTIVE_LOW` to `true` in `src/buzzer/main.cpp`. Beep count, timing and repeat interval are constants at the top of the same file.

---

## Notifications (WiFi versions)

- *Tree needs water* (high priority) when it goes low
- *Tree STILL needs water* every 4 hours until it's filled
- *Tree watered* (low priority) when it's back up
- *Tree monitor online* at boot
- a silent daily heartbeat; if it stops, the board is off or offline

You don't need to be on the same network as the board to get alerts: they go through ntfy.sh like any other push notification. Nothing depends on a server you run.

## Testing

Put the float in a glass of water, then lower the level, or short the float pin to GND for 30+ seconds. The screen should count down and switch to `LOW!`, and your phone should buzz. If it does the opposite, flip the float over on its stem, or change `CLOSED_MEANS_DRY`.

## Tweaks

At the top of `src/m5stick/main.cpp` or `src/supermini/main.cpp`:

| Constant | Default | |
|---|---|---|
| `PIN_FLOAT` | `26` (+ `32`) / `3` | GPIO the float is on |
| `CLOSED_MEANS_DRY` | `true` | flip if your float is mounted the other way |
| `DEBOUNCE_MS` | 30 s | how long a change must hold, so pouring doesn't trigger it |
| `NAG_MS` | 4 h | repeat phone alert while low |
| `HEARTBEAT_MS` | 24 h | silent "still alive" ping |
| `CHIRP_MS` | 5 min | M5Stick buzzer interval while low |
| `MUTE_MS` | 1 h | M5Stick mute length |

## License

MIT
