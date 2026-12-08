# Firmware internals

The firmware is an Arduino sketch built with PlatformIO. It joins Wi-Fi, runs the MQTT
broker, turns the received percentages into DAC outputs, and handles Bluetooth pairing.
Wire formats are in [protocol.md](protocol.md) and [provisioning.md](provisioning.md);
pins and wiring in [hardware.md](hardware.md). The commands to
[flash](../README.md#1-flash-the-firmware), [build and test](../README.md#building-and-testing)
are in the README.

Terms used on this page:

| Term | Meaning |
| --- | --- |
| MQTT broker | The server that receives published messages and passes them to subscribers; here it runs on the ESP32 itself |
| DAC | Digital-to-analogue converter: turns a number into a voltage for a gauge. The `DFRobot_GP8XXX` library is its driver |
| mDNS | Lets other devices find the ESP32 as `resmon.local` without a DNS server |
| DHCP | How the router gives the ESP32 its IP address |
| RSSI | Wi-Fi signal strength in dBm; closer to 0 is stronger (−50 good, −80 weak) |
| UART0 | The serial port that goes to USB; used for flashing and the serial log |
| NVS | Non-volatile storage: a key-value area in flash that survives reboots and uploads |
| RTC memory | A small memory that survives a software restart but not a power cut |
| Backoff | Waiting longer after each failed attempt before trying again |
| ESP-IDF | Espressif's official ESP32 SDK; the Arduino core used here is built on it |
| BLE | Bluetooth Low Energy, used only for pairing |
| I2C, pull-up | The two-wire bus to the DAC and the resistors that hold its lines high ([hardware.md](hardware.md#electrical-safety)) |
| Debounce | Ignoring the brief flicker of a button contact, here for 50 ms |

## Toolchain

[`platformio.ini`](../platformio.ini) pins everything for reproducible builds:

- `espressif32 @ 7.0.1`, which is Arduino-ESP32 core 2.0.17 on ESP-IDF 4.4.7. The
  provisioning code uses the IDF 4.4 `wifi_provisioning` API, so a core 3.x upgrade
  needs code changes.
- `mlesniew/PicoMQTT @ 1.3.0` for the broker.
- `DFRobot_GP8XXX` at a fixed 2023 commit; later commits need core 3.x.
- Partition table `min_spiffs.csv`. The partition table divides the 4 MB flash into
  areas. The Bluetooth + Wi-Fi program (about 1.6 MB) does not fit the default 1.25 MB
  app slot (the area that holds the program). `min_spiffs.csv` has two 1.875 MB app
  slots and shrinks SPIFFS, a small file system this firmware does not use, to 128 KB.
  It keeps NVS where the default table has it, so stored Wi-Fi credentials and the pairing code survive a
  switch between the two tables.
- `-DCORE_DEBUG_LEVEL=1` (errors only). Levels 0 to 2 are accepted; `config.h` stops
  the build at level 3 or higher. At level 5 the Arduino core logs the Wi-Fi password
  received during pairing; levels 3 and 4 leak no secrets but flood the serial port
  that also carries the pairing-code query.
- `-Wl,-u,btStarted` links in the Arduino Bluetooth support code. Without it, Arduino
  releases the Bluetooth memory before `setup()` and BLE pairing can never start.

## Source layout

| File | Contents |
| --- | --- |
| [`firmware/src/config.h`](../firmware/src/config.h) | All pins, addresses, topics, timings and feature flags |
| [`firmware/src/main.cpp`](../firmware/src/main.cpp) | `setup()`, `loop()` and everything that touches hardware or the network |
| `firmware/src/secrets.h` | Optional development Wi-Fi fallback, ignored by git ([details](provisioning.md#development-fallback-secretsh)) |
| [`firmware/include/`](../firmware/include) | Pure logic with no Arduino dependencies, unit-tested |
| [`firmware/test/`](../firmware/test) | Tests for the headers in `firmware/include`, using Unity (the C unit-test framework PlatformIO runs) |

The headers in `firmware/include`:

| Header | Logic |
| --- | --- |
| `metric_conversion.h` | Payload parsing and percent → 0–255 output value |
| `provisioning_logic.h` | Boot decision, network states, reconnect backoff, provisioning failure handling |
| `pop_code.h` | Pairing-code alphabet, generation and validation; BLE device name |
| `serial_command.h` | Bounded serial line buffer and the `RESMON?POP` reply |
| `button_long_press.h` | BOOT hold-and-release detector |
| `status_payload.h` | `resmon/status` JSON formatting |

Where new settings and logic go: [contributing.md](contributing.md#firmware-conventions).

## Startup

`setup()` runs once:

1. Serial at 115200 baud and the build ID.
2. BOOT button pin as input with pull-up.
3. I2C on GPIO21/22 and the DAC at `0x59`. If found: 0–5 V range, both outputs at zero.
   If not, the firmware logs it and continues without DAC writes.
4. Pairing identity: the BLE name from the Wi-Fi MAC address, and the pairing code from
   NVS (generated with the hardware RNG if missing or invalid).
5. MQTT subscriptions to the CPU and memory topics.
6. Wi-Fi: the [boot decision](provisioning.md#how-the-device-chooses-its-wi-fi) picks
   stored credentials, the `secrets.h` fallback, or pairing mode. On boots that don't
   pair, the Bluetooth memory is released.
7. Startup diagnostics: build, enabled features, serial command, pins, detected I2C
   devices, Bluetooth controller state, Wi-Fi boot reason and state, MQTT state, status
   topic and free heap.

## Main loop

`loop()` doesn't block, with two known exceptions:

- a `resmon/status` subscriber that stops reading can stall it
  ([known limitation](protocol.md#known-limitation));
- when provisioning gives up and switches to the `secrets.h` fallback while the
  provisioning manager is still running, shutting the manager down can wait once for up
  to 5 s (the BLE cleanup delay).

Each pass:

- reads the BOOT button (50 ms debounce);
- reads at most 64 bytes of serial input;
- runs the network state machine (provisioning events, connect and reconnect);
- services the MQTT broker, once it has started;
- publishes `resmon/status` when due;
- after the 5 s timeout, lowers a stale metric by one step every 50 ms;
- refreshes the DAC outputs once a second;
- prints a status line every 60 s.

Events from the Arduino network task only set flags; all decisions happen in `loop()`.

### Wi-Fi and reconnects

The firmware owns the reconnect policy; the Arduino core's auto-reconnect is turned off,
and only one connection attempt runs at a time:

- When a disconnect event ends an attempt, the next one waits the current backoff
  delay. The delay starts at 5 s and doubles with every attempt, up to 60 s.
- An attempt that produces no result within 30 s is abandoned, and the next one starts
  immediately.
- Once connected, the delay goes back to 5 s.

While connecting, the firmware logs a line at most every 10 s with the last disconnect
reason and the time to the next attempt. The DAC decay and the
BOOT button keep working while Wi-Fi is down.

On the first successful connection the firmware starts mDNS (`resmon.local`, service
`_mqtt._tcp`) and the broker on port 1883. Both keep running across later reconnects.
If mDNS fails to start, the firmware retries every 30 s while Wi-Fi is connected.
The DHCP host name is `resmon`.

Wi-Fi modem sleep is turned off (`WIFI_DISABLE_MODEM_SLEEP`), because with modem sleep
some routers stop delivering multicast to the ESP32 and `resmon.local` stops resolving.
Wi-Fi and BLE can only run together with modem sleep, so it stays on while the Bluetooth
controller is enabled (during pairing) and is turned off once BLE has stopped. This
raises the board's average current draw.

You may see one extra connect attempt after the first disconnect of each boot; the
Arduino core makes it on its own.

IP address, SSID and RSSI for diagnostics are read from the `GOT_IP` event and directly
from the Wi-Fi driver, because the Arduino `WiFi` accessors report nothing after the
provisioning manager has started Wi-Fi itself.

### Outputs

If the DAC is found, `initDac()` sets both outputs to DAC code 0, and they stay there
until the first valid message for them arrives. A valid payload (`0..100`; anything
else is ignored) is quantised to 256 steps (0–255). That value is scaled to the GP8413's
15-bit code (0–32767), so 100 % is the top of the 0–5 V range. It is written to the DAC
at once, and the outputs are also refreshed every second. After 5 s without an update
a metric falls by one step every 50 ms until it reaches zero. Re-pairing with the
BOOT button sets both outputs to zero before the restart.

## Serial output

The serial port (UART0, 115200 baud) carries human-readable diagnostics and the
pairing-code query. Output is rate-limited so the query stays usable:

- `Reset reason: …` at boot. `power-on` means a power cut, plugging in USB, or the
  EN/RESET button (including the reset an upload tool does); `software restart`
  follows re-pairing and provisioning retries. Anything else means the board restarted
  on its own (crash, watchdog or brownout);
- `DAC values: cpu=… mem=…` only when the values change, at most every 10 s;
- `MQTT client connected: <id> (clients=N)` and `MQTT client disconnected: …`, which
  show when the daemon (or another client) comes and goes;
- a `Status:` line every 60 s. While connected it reads
  `Status: wifi=connected ip=… rssi=… source=… mdns=… mqtt=… clients=… dac=… cpu=… mem=… heap=… min_heap=… status_last=…`;
  otherwise `Status: wifi=<state> source=… last_reason=… mqtt=… dac=… cpu=… mem=… heap=… min_heap=… status_last=…`.
  `last_reason` (also in the `Wi-Fi: connecting` line) is the ESP-IDF Wi-Fi disconnect
  reason code, for example 201 network not found, 202 authentication failed, 15
  handshake timeout (often a wrong password) or 200 access point lost (weak signal);
  see the [full list](https://docs.espressif.com/projects/esp-idf/en/v4.4.7/esp32/api-guides/wifi.html#wi-fi-reason-code).
  `clients` is the number of connected MQTT clients; `cpu` and `mem` are the current
  0–255 output values; `status_last` is the time since the last status publish attempt,
  which does not confirm delivery;
- the pairing hint line every 30 s while in pairing mode.

The SSID is printed once per connection; passwords are never printed.

## Storage

| Data | Where | Cleared by |
| --- | --- | --- |
| Wi-Fi credentials | ESP-IDF Wi-Fi storage in NVS (not encrypted) | BOOT gesture, flash erase |
| Pairing code | NVS namespace `resmon`, key `pop` | Flash erase only |
| Re-pairing request | NVS namespace `resmon`, key `prov_req` | Next boot |
| Failed provisioning starts | RTC memory (survives a software restart, lost on power-off) | See [provisioning.md](provisioning.md#firmware-behaviour-worth-knowing) |

The `secrets.h` fallback is applied with RAM-only Wi-Fi storage and is never written to
NVS.

## Configuration reference

Selected settings from [`config.h`](../firmware/src/config.h):

| Setting | Value | Purpose |
| --- | --- | --- |
| `FIRMWARE_BUILD_ID` | a short build name | Reported in diagnostics and `resmon/status` |
| `I2C_SDA_PIN`, `I2C_SCL_PIN` | 21, 22 | I2C bus |
| `DAC_I2C_ADDRESS` | `0x59` | GP8413 DAC |
| `CPU_OUTPUT_CHANNEL`, `MEM_OUTPUT_CHANNEL` | 0, 1 | DAC channels |
| `METRIC_TIMEOUT_MS` | 5000 | Time without updates before a metric decays |
| `BOOT_BUTTON_MIN_HOLD_MS`, `BOOT_BUTTON_MAX_HOLD_MS` | 5000, 15000 | Re-pairing hold window |
| `MDNS_HOSTNAME` | `"resmon"` | mDNS and DHCP host name |
| `MDNS_RETRY_INTERVAL_MS` | 30000 | Retry interval if mDNS failed to start |
| `WIFI_DISABLE_MODEM_SLEEP` | `true` | Keep the radio awake while Bluetooth is off |
| `WIFI_RECONNECT_MIN_MS`, `WIFI_RECONNECT_MAX_MS` | 5000, 60000 | Reconnect backoff |
| `PROV_STOP_AFTER_SUCCESS_MS`, `PROV_BLE_CLEANUP_DELAY_MS` | 30000, 5000 | How long BLE stays up after a successful pairing |
| `PROV_START_MAX_ATTEMPTS` | 3 | Failed provisioning starts before giving up |
| `MQTT_BROKER_PORT` | 1883 | Broker port |
| `CPU_TOPIC`, `MEM_TOPIC`, `STATUS_TOPIC` | `resmon/cpu`, `resmon/mem`, `resmon/status` | MQTT topics |
| `ENABLE_STATUS_TOPIC` | 1 | Add `-DENABLE_STATUS_TOPIC=0` to `build_flags` in `platformio.ini` to disable the status topic |
| `STATUS_INTERVAL_MS` | 10000 | Status publish interval |
