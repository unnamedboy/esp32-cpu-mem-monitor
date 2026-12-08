# Roadmap

What already works is listed under [Features](../README.md#features) and
[Status and limitations](../README.md#status-and-limitations) in the README.

## Next

1. **Validate on hardware**. Run the [hardware checklist](provisioning.md#testing-on-hardware),
   check that a status subscriber receives one message every 10 s without disturbing the
   gauges, and that a subscriber which stops reading is dropped by MQTT keep-alive before
   it can stall the firmware loop ([known limitation](protocol.md#known-limitation)).
2. **Pair end to end** from the Windows wizard against a real device, including the USB
   pairing-code read through the bench board's CH340 USB-serial chip.
3. **Finish benching the analogue chain**: identify the exact DAC module and its supply and pull-up voltage,
   confirm the gauges' input requirements and any conditioning they need, check scale
   accuracy, and complete the [connection table](hardware.md#connections).
4. **Validate the backlight supply**: the 5 V → 12 V boost converter that powers the
   gauge backlights ([power](hardware.md#power)), under the real backlight load.
5. **Disk activity in the daemon**: sample disk throughput locally for diagnostics. It
   will not be published or given a gauge until there is hardware for it.

## Open hardware decisions

- Which DAC module is on the bench, and whether it matches the GP8413 firmware target.
- Whether the gauges accept 0–5 V directly or need current drive, buffering,
  attenuation or calibration.
- More gauges (disk, network) need more DAC channels: the GP8413 has two. Pick the
  hardware once the number of gauges and their voltage requirements are known.
- Total 12 V backlight current, whether the boost converter has enough continuous
  current and thermal margin, and whether the rail needs a switch, fuse or connector
  harness.
- Which 5 V supply feeds the boost converter (see the
  [safety note](hardware.md#electrical-safety)).
- Enclosure material, antenna clearance, and how users reach the BOOT button (or, on
  boards without one, the GPIO0 and GND pins).

## Open software decisions

- **Encrypting stored credentials** (currently unencrypted, see the
  [security model](provisioning.md#security-model)). Enabling encryption on real
  devices is a deliberate production step: key handling, recovery, firmware updates and
  factory reset have to be designed first.
- **Disk gauge semantics**: active-time percentage or normalised throughput.
- **Provisioning more than Wi-Fi.** The device name, MQTT port and topics are compile-time
  settings. Provisioning them would need a custom provisioning endpoint with versioned,
  validated settings that leave a working configuration intact on error.
- **PCs without Bluetooth LE.** There is no fallback yet. If one is added (for example
  SoftAP, where the ESP32 opens its own temporary Wi-Fi access point), it should only exist during provisioning and must be authenticated and
  encrypted, never a plaintext or permanent configuration API.
- **Password recall on the PC.** The daemon never stores the Wi-Fi password. If a later
  workflow needs to resend it, it should be opt-in and protected with Windows DPAPI (per-user
  encryption built into Windows).
