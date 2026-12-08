# Architecture

```text
 Windows PC                                   ESP32
+-----------------------------+              +------------------------------+
| ResourceMonitorDaemon       |  resmon/cpu  | MQTT broker (port 1883)      |
|   CPU/RAM sampler ----------+------------->|   validate, clamp, map       |
|                             |  resmon/mem  |          |                   |
|                             +------------->|          v                   |
|                             |              |   I2C DAC ---> CPU gauge     |
|                             |              |           ---> MEM gauge     |
|   status log <--------------+--------------+-- resmon/status every 10 s   |
|                             |              |                              |
|   pairing wizard -----------+---- BLE ---->|   Wi-Fi provisioning         |
|   pairing-code reader ------+---- USB ---->|   pairing-code query         |
+--------------+--------------+              +------------------------------+
               |
               v  optional: logs, metrics and status to your own Grafana Loki
```

## Responsibilities

**The daemon** knows how busy the PC is. It samples, formats and publishes percentages,
manages the connection, and helps the user pair a device. It knows nothing about DAC
channels, output scaling or gauge behaviour.

**The firmware** owns everything physical: it maps percentages to DAC codes, clamps
them, and decides what the gauges show when data stops arriving. It does not depend on
the daemon to reach a safe state: a stale metric starts falling after 5 s and reaches
zero within about 13 s more ([timing](protocol.md#metric-payloads)).

## Design decisions

- **The ESP32 hosts the broker.** One PC and one device on a home or lab network need no
  separate MQTT server. The device is reachable as `resmon.local` via mDNS; the pairing
  wizard also saves its IP address as a fallback for networks where mDNS is unreliable.
- **Plain MQTT on a trusted LAN.** Messages are sent once without acknowledgement
  ([QoS 0](protocol.md)), nothing is retained, and there is no authentication or TLS
  encryption. The latest value is all that matters, and losing a sample is harmless.
  The cost: anything on the LAN can publish to the gauges, or subscribe to `resmon/cpu`
  and `resmon/mem` and see when the PC is busy or idle. It can also read the device
  status or publish a fake one. For that reason the status contains no network
  identifiers, and the daemon validates and rate-limits status messages before it
  forwards them.
- **Minimal payloads.** A metric is a bare decimal string, and the topic says which
  metric it is. This keeps the firmware parser trivial and easy to test.
- **Credentials belong to the device.** Wi-Fi credentials go from the wizard to the
  ESP32 over an encrypted BLE session and are stored only there. The session uses the
  standard Wi-Fi provisioning of ESP-IDF (Espressif's ESP32 SDK), so there is no custom
  crypto. The daemon never stores the Wi-Fi password. The optional `secrets.h`
  development fallback is the exception: it keeps the password in plain text in your
  source tree and firmware build.
- **Non-blocking by design.** The firmware's `loop()` and the daemon's sampling loop
  don't wait for the network; connecting, reconnecting and pushing to Loki happen in the
  background with bounded backoff. The firmware has two known exceptions, listed in
  [firmware.md](firmware.md#main-loop).
- **Optional hardware fails safe.** The firmware compiles and runs without a DAC and
  reports it in its diagnostics. The daemon runs without a device and keeps retrying.
- **Testable cores.** Firmware decisions live in headers under `firmware/include` that
  make no Arduino or hardware calls, so they can be unit-tested (with Unity, the C test
  framework PlatformIO runs); the daemon's protocol, settings and wizard logic are tested without
  hardware against fakes and loopback servers.

## Where to read next

| Topic | Document |
| --- | --- |
| MQTT topics and payloads | [protocol.md](protocol.md) |
| Pairing, security model, BLE protocol | [provisioning.md](provisioning.md) |
| Firmware structure and behaviour | [firmware.md](firmware.md) |
| Daemon structure and behaviour | [daemon.md](daemon.md) |
| Optional Loki forwarding | [loki.md](loki.md) |
| Parts, wiring, safety | [hardware.md](hardware.md) |
| What's next | [roadmap.md](roadmap.md) |
