# ESP32-BLEScale

An ESP32 Arduino library that connects to Bluetooth LE coffee scales: **Acaia, Bookoo, Felicita, Decent, Skale, Timemore, Varia, DiFluid, Eureka** and more. It reads the weight and battery level, and sends tare and timer commands. It finds and connects to a scale by itself, and reconnects when the scale comes back.

It is built on [NimBLE-Arduino](https://github.com/h2zero/NimBLE-Arduino) (≥ 2.5.0) and used in production in the *The One SG Drive* grind-by-weight grinder controller.

## Supported scales

| Scale | Detected by name | Tare | Timer | Battery | Tested on hardware |
|---|---|---|---|---|---|
| Acaia Pearl S / Lunar 2021 / Pyxis / Cinco ("new" protocol) | `ACAIA` `LUNAR` `PYXIS` `PROCH` `PEARL` `CINCO` … | ✓ | ✓ | ✓ | ✓ Pearl S |
| Acaia, older models (service 1820) | same names | ✓ | ✓ | – | ✓ (v1.x) |
| Bookoo Themis (mini / ultra) | `BOOKOO_SC` | ✓ | ✓ | ✓ | ✓ |
| Felicita Arc / Incline / Parallel | `FELICITA` (or nameless, service FFE0) | ✓ | ✓ | ✓ | ✓ |
| Decent Scale | `Decent…` | ✓ | ✓ | – | – |
| Espressi Scale | `EspressiScale…` | ✓ | ✓ | – | – |
| Hiroia Jimmy | `HIROIA…` | ✓ | – | – | – |
| Atomax Skale 2 | `Skale…` | ✓ | – | – | – |
| Eureka Precisa | `CFS-9002`, `LSJ-001` | ✓ | ✓ | – | – |
| SmartChef | `…smartchef…` | software | – | – | – |
| DiFluid Microbalance / Microbalance Ti | `…microbalance…`, `…mb ti…` | ✓ | start/stop | – | – |
| Varia Aku / Aku Mini | `…varia aku…`, `…aku mini…` | ✓ | ✓ | – | – |
| Timemore Scale | `…timemore scale…` | ✓ | ✓ | – | – |
| Timemore Basic 3 / Dot | `…basic3…`, `…basic 3…`, `TES017`, `Dot…` | ✓ | ✓ | ✓ | – |
| Blackcoffee.io | `…blackcoffee…`, `…my_scale…` | software | – | – | – |
| Futula / LFSmart (Lefu) | `…lfsmart scale…`, `…lefu…` | ✓ | – | ✓ | – |
| WeighMyBru (DIY) | `…weighmybru…` | ✓ | ✓ | – | – |
| WeighMaster ECS-02 / Mantabrew | `…weighmaster…`, `…mantabrew…` | ✓ | ✓ | – | – |
| DIY "mpy-coffee" (MicroPython) | `…mpy-coffee…` | software | – | – | – |
| DIY "coffee-scale" (Rust) | `…coffee-scale…` | software | – | – | – |

- **Name matching:** case-insensitive. `…x…` means "contains", `x…` means "starts with".
- **Software tare:** for scales without a tare command, the current weight becomes the zero point. `supportsTare()` tells you which kind of tare a scale uses.
- **Protocol sources:** the protocols for the scales without a ✓ in the last column follow the open-source [Beanconqueror](https://github.com/graphefruit/Beanconqueror) app (`src/classes/devices`), byte for byte, apart from the notes below. They are implemented but not yet tested here on real hardware. Reports, logs and fixes are very welcome.

## Installation

This library isn't in the Arduino or PlatformIO library registries (yet), so you install it straight from GitHub. That's easy in both environments.

### Requirements

- **Board:** an ESP32 with Bluetooth LE, i.e. ESP32, ESP32-S3, ESP32-C3, ESP32-C6 or ESP32-H2. The ESP32-S2 has no Bluetooth.
- **Arduino-ESP32 core:** 2.x or 3.x. Tested with 2.0.x (PlatformIO `espressif32`) and 3.3 (pioarduino).
- **[NimBLE-Arduino](https://github.com/h2zero/NimBLE-Arduino) ≥ 2.5.0.** PlatformIO installs it automatically; in the Arduino IDE you install it once, see below.

### PlatformIO

Add the repository URL to `lib_deps` in your `platformio.ini`:

```ini
[env:esp32dev]
platform = espressif32
board = esp32dev
framework = arduino
lib_deps =
    https://github.com/isPointless/ESP32Arduino-BLEScale.git
```

That's all. On the next build PlatformIO downloads the library, and through its `library.json` also the right NimBLE-Arduino version. Then use `#include <BLEScale.h>` in your code.

- **Pin a version:** add `#<tag or commit>` to the URL, so an update here can't change your build unexpectedly:
  ```ini
  lib_deps = https://github.com/isPointless/ESP32Arduino-BLEScale.git#v2.0.0
  ```
  If that tag doesn't exist yet, use a commit hash from the GitHub history instead.
- **Update:** with an unpinned URL, run `pio pkg update` (or delete the `.pio/libdeps` folder). With a pinned URL, change the tag or commit.
- **Local copy:** to work on the library itself, clone it into your project's `lib/` folder, or link to a clone elsewhere:
  ```ini
  lib_deps = ESP32-BLEScale=symlink:///path/to/ESP32Arduino-BLEScale
  ```

### Arduino IDE (1.8 or 2.x)

1. **Install the ESP32 boards**, if you haven't already: *Tools → Board → Boards Manager*, search for **esp32** and install *esp32 by Espressif Systems*.
2. **Install NimBLE-Arduino:** *Sketch → Include Library → Manage Libraries…*, search for **NimBLE-Arduino** (by h2zero) and install version **2.5.0 or newer**.
3. **Download this library:** on [the GitHub page](https://github.com/isPointless/ESP32Arduino-BLEScale), click **Code → Download ZIP**. Don't unzip it.
4. **Add it:** *Sketch → Include Library → Add .ZIP Library…* and pick the downloaded ZIP.
5. **Try an example:** *File → Examples → ESP32-BLEScale → BasicScale* (it may appear under *Examples from Custom Libraries*). Select your ESP32 board and upload, then open the Serial Monitor at 115200 baud.

- **Alternative to steps 3–4:** clone the repository straight into your Arduino libraries folder (usually `Documents/Arduino/libraries`). Updating is then just `git pull`.
  ```sh
  cd ~/Documents/Arduino/libraries
  git clone https://github.com/isPointless/ESP32Arduino-BLEScale.git
  ```
- **Update a ZIP install:** delete the old `ESP32Arduino-BLEScale…` folder from your Arduino libraries folder, then repeat steps 3–4.

### arduino-cli

```sh
arduino-cli lib install "NimBLE-Arduino"
arduino-cli config set library.enable_unsafe_install true   # needed once, to install from a Git URL
arduino-cli lib install --git-url https://github.com/isPointless/ESP32Arduino-BLEScale.git
```

### Troubleshooting the installation

- **`NimBLEDevice.h: No such file or directory`:** NimBLE-Arduino isn't installed (Arduino IDE step 2).
- **Errors in NimBLE, or `ble_…` functions missing:** your NimBLE-Arduino is older than 2.5.0. Update it.
- **Compiles but never finds a scale:** check that the scale is on and not connected to its phone app (most scales accept one connection at a time). Then turn on debugging with `BLEScale scale(true);` to see what is found.

## Quick start

```cpp
#include <BLEScale.h>

BLEScale scale;

void setup() {
    Serial.begin(115200);
    NimBLEDevice::init("");                  // the library leaves initialising NimBLE to you
}

void loop() {
    if(scale.manage(true, true)) {           // connect = true, maintain = true
        Serial.println("Connected to " + scale.connected_name);
    }
    if(scale.newWeightAvailable()) {
        Serial.println(scale.getWeight());   // grams
    }
}
```

**Examples** (*File → Examples → ESP32-BLEScale*):
- **BasicScale:** everything in `loop()`. Prints the weight and battery level; serial commands try tare, timer, beep and disconnect.
- **ScaleTask:** the scale runs in its own FreeRTOS task, as a real device should, and the application stops at a target weight.
- **PlatformIO:** BasicScale as a PlatformIO project, using the library straight from this repository.

## API

| Call | |
|---|---|
| `bool manage(bool connect, bool maintain, String mac = "")` | Call every few ms, from **one** task only. `connect` = look for a scale, `maintain` = keep the connection (both false = disconnect). `mac` = only this scale (`""` = any supported scale). Returns `true` once when a new connection is ready. |
| `void requestTare()` | Tare (or software tare). |
| `void requestTimer(ScaleTimer::START / STOP / RESET)` | Timer, where the scale has one. |
| `void requestBeep()` | Short audible signal: Bookoo (timer start/stop), WeighMaster (buzzer). Does nothing on other scales. |
| `void requestDisconnect()` | Drop the connection (`manage()` connects again if `connect` is true). |
| `bool newWeightAvailable()` | `true` once per new weight message (clears the flag). |
| `float getWeight()` | Grams. After a software tare, relative to it. |
| `unsigned long msSinceWeight()` | Time since the last weight message. Use it as a safety check: **never act on a stale weight**. |
| `bool isConnected()` / `bool isConnecting()` | Connected means the scale is identified and its handshake is done, so weights are flowing. |
| `int getBatteryLevel()` | 0–100 %, or −1 if the scale hasn't reported it (yet). |
| `unsigned long getTimer()` | Acaia timer in seconds. |
| `ScaleType getType()`, `static const char* typeName(ScaleType)` | Which scale is connected. |
| `bool supportsTare()`, `bool supportsTimer()` | Capabilities of the connected scale. |
| `String connected_name`, `connected_mac` | Set once the connection is ready. Store the MAC to connect only to that scale later. |

**Threading:**
- Everything that talks to the scale runs inside `manage()`. Connecting blocks it for a moment, so on a real device give it its own task (see *ScaleTask*).
- All `request…()` calls and getters are safe from any task. A request is carried out by the next `manage()` call. Only one request of each kind is kept pending: a second `requestTimer()` before `manage()` has run replaces the first.
- The NimBLE callbacks only set flags. They never free or reset anything `manage()` might be using.

**Connection behaviour:**
- **BLE supervision timeout:** 1 s, so a scale that's switched off or out of range is noticed quickly.
- **Silent scale:** a connected scale that sends no weight for 5 s gets disconnected and reconnected.
- **Cooldown:** 1.5 s after a disconnect before connecting again. Reconnecting straight away fails on several scales.
- **Acaia identify:** a new-protocol Acaia keeps sending its "info" message until it accepts the identify. The identify is then sent again, at most every 500 ms.

**Debugging:** `BLEScale scale(true);` logs scale events, every command sent (in hex), a status line every 5 s and messages that couldn't be decoded.

## Notes on the protocols

- **Acaia (new):** a frame is `EF DD <cmd> <len> <len−1 data bytes> <ck1> <ck2>`, so `len + 5` bytes, because the length byte counts itself. Both checksum bytes are verified: `ck1` is the sum of the even positions and `ck2` the sum of the odd positions, counted from the length byte. Versions before 2.0 read one byte too much per frame and dropped most weight messages.
- **Bookoo:** only weight messages (`03 0B …`) are decoded. Other messages, such as command acknowledgements, used to show up as bogus weights.
- **Felicita:** the identify and notification request are kept from v1.x, which is field-tested. Beanconqueror sends nothing on connect.
- **Skale:** negative weights are decoded as plain 16-bit two's complement. Beanconqueror's byte-wise conversion gives wrong values above 200.1 g.
- **Timemore Dot:** detected by its model code `TES017`, a Timemore name containing "dot", or a name starting with "Dot". Beanconqueror accepts any name containing "dot", which would also connect to devices like an "Echo Dot".

## Changelog

**2.0.0**
- 20 scale protocols, with detection by name and service, and software tare.
- Thread-safe API: `requestTare()`, `requestTimer()`, `requestBeep()`, `requestDisconnect()`.
- Battery level for Bookoo, Felicita, Timemore Basic/Dot and Futula, plus Acaia as before.
- Fixed: Acaia frame length and checksum, bogus Bookoo weights, crashes when a disconnect raced a command, failed reconnects to a known scale, and "connected" being reported before the handshake was done.
- Faster detection of a lost scale, and a cooldown before reconnecting.
- Depends on upstream NimBLE-Arduino ≥ 2.5.0 instead of a bundled modified copy, because the MTU-exchange fix is upstream now.

## Credits

### A big thank-you to Beanconqueror

Support for most of the scales in this library exists thanks to **[Beanconqueror](https://github.com/graphefruit/Beanconqueror)** by graphefruit and its contributors. It's a free, open-source coffee app that connects to more scales than anything else out there. The protocols of the Decent, Espressi, Hiroia Jimmy, Skale, Eureka Precisa, SmartChef, DiFluid, Varia Aku, Timemore, Blackcoffee, Futula, WeighMyBru, WeighMaster and the DIY scales come from their scale drivers (`src/classes/devices`): the services, characteristics, message layouts and command bytes. The Felicita battery scaling comes from there too. Years of reverse engineering and real-world testing by their community made this possible.

Like Beanconqueror, this library is licensed under the GPL-3.0. If you like it, give it a star or use the app. It's great.

## License

Copyright © 2025-2026 isPointless and contributors.

Licensed under the **GNU General Public License v3.0 or later** (GPL-3.0-or-later), see [LICENSE](LICENSE).

In short: you may use, modify and share this library, also in products you sell. If you distribute a program or device firmware that includes it, that program must also be released under the GPL-3.0, with its source available to everyone who receives it. Versions up to 1.2 were released under the Apache License 2.0.
