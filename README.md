# ESP32 CPU/MEM Monitor

This repository implements a working prototype for a Windows-to-ESP32 resource monitor.
The Windows daemon samples CPU and memory usage, publishes MQTT payloads, and the ESP32 hosts the broker and drives two DAC outputs for a live analogue display.

## What is implemented today

### Windows daemon

The .NET app in [daemon/ResourceMonitorDaemon](daemon/ResourceMonitorDaemon) currently does the following:

- samples local CPU usage with Windows Performance Counters;
- reads total/used RAM via the Windows memory API;
- formats percentages in a stable one-decimal invariant format;
- publishes values to the ESP32 MQTT broker on `resmon.local:1883`;
- sends metrics on `resmon/cpu` and `resmon/mem`;
- includes a tray UI with pause/resume controls and a notification when the ESP32 becomes unreachable;
- logs connection events to `daemon.log`, which the tray menu opens;
- clamps values to the valid `0.0..100.0` range before publishing.

### ESP32 firmware

The firmware in [firmware/src/main.cpp](firmware/src/main.cpp) currently does the following:

- connects to Wi-Fi as a station with modem sleep disabled, without blocking startup, and reconnects on its own after the link drops;
- advertises the device via mDNS as `resmon.local`;
- hosts a small MQTT broker with PicoMQTT on port 1883;
- subscribes to `resmon/cpu` and `resmon/mem`;
- validates incoming payloads and ignores malformed or out-of-range values;
- updates two DAC channels for CPU and memory output;
- fades stale metrics back toward zero after the configured timeout;
- logs startup diagnostics, Wi-Fi and MQTT client connection changes, and periodic health lines over the serial port (see [Troubleshooting](#troubleshooting-gauges-drop-to-zero-after-running-for-a-while)).

### Shared configuration and contract

- MQTT contract: [COMMUNICATION.md](COMMUNICATION.md)
- Hardware design/status: [HARDWARE.md](HARDWARE.md)
- roadmap and future phases: [DEVELOPMENT_PLAN.md](DEVELOPMENT_PLAN.md)
- firmware configuration: [firmware/src/config.h](firmware/src/config.h)

## Runtime contract

- broker host: `resmon.local`
- broker port: `1883`
- CPU topic: `resmon/cpu`
- memory topic: `resmon/mem`
- payload: plain ASCII percentage, for example `42.5`
- transport: MQTT only
- QoS: 0 (at-most-once)

The ESP32 treats each metric independently and expires stale values after a five-second timeout before decaying toward zero.

## Key repository layout

- [platformio.ini](platformio.ini) — PlatformIO project configuration for the ESP32 firmware
- [firmware/src](firmware/src) — firmware source, Wi-Fi config, MQTT settings, and DAC logic
- [firmware/include](firmware/include) — shared firmware helpers such as metric conversion
- [daemon/ResourceMonitorDaemon](daemon/ResourceMonitorDaemon) — Windows daemon app
- [daemon/ResourceMonitorDaemon.Tests](daemon/ResourceMonitorDaemon.Tests) — small smoke tests for formatting and clamping logic
- [assets/SQ52_CPU_MEM_1to1.svg](assets/SQ52_CPU_MEM_1to1.svg) — front-panel sticker asset for a CPU/MEM gauge face, intended as a replacement for a generic voltmeter face

## Local setup

### Firmware secrets

Real Wi-Fi credentials must not be committed to git.

Create a local secrets file from the example:

```powershell
Copy-Item firmware\src\secrets.example.h firmware\src\secrets.h
```

Then edit [firmware/src/secrets.h](firmware/src/secrets.h) locally with your SSID and password:

```cpp
const char* WIFI_SSID = "your-wifi-ssid";
const char* WIFI_PASSWORD = "your-wifi-password";
```

### Build and test

C# daemon tests:

```powershell
dotnet run --project daemon\ResourceMonitorDaemon.Tests\ResourceMonitorDaemon.Tests.csproj
```

PlatformIO firmware build/tests:

```powershell
platformio test
```

## Current status and caveats

This project is no longer in the “early concept” stage. The current prototype already has:

- a working Windows-side metrics publisher;
- an ESP32-side MQTT broker and DAC controller;
- topic-based communication and payload validation;
- stale metric decay and safe DAC clamping.

Known limitations still present:

- firmware Wi-Fi setup is still static/local rather than a first-run provisioning flow;
- the daemon still uses hard-coded MQTT host and topic defaults;
- the firmware cannot tell when Wi-Fi stays associated but stops passing traffic, and the main loop has no watchdog, so either case still needs a manual reset;
- hardware wiring and enclosure decisions are still tracked in the design docs rather than being treated as final production assembly;
- the project is still a prototype and should be considered “functional lab build” rather than a finished product.

## Troubleshooting: gauges drop to zero after running for a while

Both gauges falling to zero means the ESP32 has received no MQTT data for longer than `METRIC_TIMEOUT_MS` (5 s by default) and is fading the outputs as designed. Work out which side lost the link:

1. Check that sending is not paused. If the tray menu offers `▶ 恢复发送 (Resume)`, it is.
2. Open `daemon.log` (tray menu → `查看日志 (Log)`, or double-click the tray icon). A warning `MQTT connection to ESP32 lost`, or an error `Unable to connect to ESP32 MQTT broker`, means the PC cannot reach the broker; when the link comes back the log says how long the broker was unreachable. `MQTT publish failed` followed by `MQTT session to ESP32 still up; resuming` was a one-off failure and can be ignored.
3. Check the broker from the PC:

   ```powershell
   Test-NetConnection resmon.local -Port 1883
   ```

   - The name does not resolve: nothing is answering mDNS for `resmon.local`, so the ESP32 is offline or its mDNS responder is not running.
   - `TcpTestSucceeded : False` at the ESP32's address: the board is on the network but its broker is not accepting connections.
   - `RemoteAddress` differs from the `IP address:` line in the ESP32 serial log: another host answered. Other devices on a LAN, such as a Home Assistant box, often run their own MQTT broker, so an open port 1883 alone does not identify the ESP32.
4. Read the ESP32 serial log. Unplugging USB power reboots the board and clears the evidence, so keep the board attached to a PC running `pio device monitor` (from the repository root) while you reproduce the problem. Lines to look for:
   - `Reset reason:` at boot. Anything other than `power-on` or `external pin` means the board rebooted on its own (crash, watchdog or brownout).
   - `WiFi lost`, `WiFi disconnect events: ...` with the last disconnect reason, and `WiFi reconnected after N s`.
   - `MQTT client connected` and `MQTT client disconnected`, which show when the daemon came and went as seen from the ESP32.
   - `Health:`, printed every `HEALTH_LOG_INTERVAL_MS` (30 s by default). `mqttClients=0` while `wifi=connected` means the daemon is not connected; a `heap` value that keeps shrinking over hours points to a memory leak.

## Documentation

For the exact contract, hardware assumptions, and roadmap, see:

- [COMMUNICATION.md](COMMUNICATION.md)
- [HARDWARE.md](HARDWARE.md)
- [DEVELOPMENT_PLAN.md](DEVELOPMENT_PLAN.md)
- [daemon/IMPLEMENTATION_SUMMARY.md](daemon/IMPLEMENTATION_SUMMARY.md)
