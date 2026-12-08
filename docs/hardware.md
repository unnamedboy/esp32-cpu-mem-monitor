# Hardware

The ESP32 receives CPU and memory percentages over MQTT and drives two analogue gauges
through an external two-channel I2C DAC. The hardware is a prototype. On the bench, the
DAC answers at `0x59` and both gauges follow live CPU and memory values from the
daemon. The exact DAC module, its supply and pull-ups, the gauges' input requirements
and the backlight wiring are not verified yet.

A CPU/MEM gauge face for a generic square panel voltmeter is in
[`assets/SQ52_CPU_MEM_1to1.svg`](../assets/SQ52_CPU_MEM_1to1.svg) (printed at 1:1).

## Parts

| Part | Status | Notes |
| --- | --- | --- |
| ESP32-WROOM-32 development board | Confirmed | Controller; USB-C power and flashing during development |
| MOC9686 ESP32 expansion shield | Confirmed | Carrier with GPIO, 3.3 V, 5 V, GND and labelled I2C headers |
| Full-size solderless breadboard | Confirmed | Separate prototype area |
| GP8413-compatible I2C DAC (DFRobot GP8XXX driver) | Working on the bench | Answers at I2C address `0x59`, output range set to 0–5 V. Exact module, connector labels and wiring not yet documented. |
| Two analogue panel voltmeters | Working on the bench | Driven from the DAC outputs; the needles follow live values. Signal input requirements not yet documented. The firmware sets the DAC to a 0–5 V range (module output not yet verified), so a 0–5 V DC panel voltmeter would match in scale (gauge input, DAC drive capability and loading not yet verified). Backlights are planned for a 12 V rail (backlight voltage and current rating unverified). |
| 5 V → 12 V boost converter (Amazon ASIN `B0C2H6PFVH`) | Selected | Intended to power the voltmeter backlights only. Which 5 V supply feeds it is undecided. Needs bench validation. |
| M5Stack Unit DAC2 | Optional candidate | Not selected; part, pinout, address and power requirements not documented |

## Electrical safety

- **The MOC9686 `DC IN` is labelled 6–9 V.** Never connect 12 V to it.
- **ESP32 GPIO is 3.3 V logic.** Don't connect 5 V (or 12 V) signals to a GPIO without a
  level shifter, divider or other documented conditioning.
- **The 12 V backlight rail is separate.** It is planned to come from the boost converter
  and feed only the voltmeter backlights. Don't power the converter from the carrier's
  5 V header or from USB until the backlight input current has been measured against
  that supply's limit. Keep it away from `DC IN`, GPIO, I2C and the DAC
  outputs. Before permanent wiring it still needs a measured current budget, a polarity
  check, a switch/fuse decision and a grounding plan.
- **Check the DAC's I2C pull-ups before connecting it.** GPIO21 and GPIO22 are 3.3 V
  and not 5 V tolerant. Find out which voltage the module's SDA/SCL pull-up resistors
  go to. If the module is powered from 5 V and pulls I2C up to 5 V, power its logic from
  3.3 V only if the module's documentation allows a 3.3 V supply with the needed 0–5 V
  output range; otherwise put a level shifter between it and the ESP32. (The module's
  details are not yet verified.)
- **The DAC's 0–5 V range is an output domain** (DAC → gauges), not an ESP32 input.
- **Missing hardware is fine.** If no DAC answers at startup, the firmware logs
  `DAC not found at 0x59; running without external DAC` and keeps running without
  writing outputs.

## Power

| Rail | Source | Loads | Status |
| --- | --- | --- | --- |
| 5 V / USB | USB-C | ESP32 board and carrier | Confirmed for development; keep USB-C reachable for flashing and serial. The firmware turns Wi-Fi modem sleep off, which raises the average current draw (not measured) |
| 3.3 V logic | Board/carrier regulator | ESP32 GPIO and I2C | Confirmed |
| DAC output | DAC module | CPU and memory gauge inputs | Configured 0–5 V (module output unverified); gauge requirements unverified |
| 12 V backlight | Boost converter; its 5 V input source is undecided and unverified | Voltmeter backlights only | Selected; verify voltage under load, input current, polarity and heat |

Check the boost converter's continuous current rating, wire colours, protection and
thermal limits against the purchased module, not a generic listing, before sizing
wiring, fusing or enclosure clearance.

## Pins and bus

All assignments live in [`firmware/src/config.h`](../firmware/src/config.h).

| Function | Setting | Direction | Voltage domain | Notes |
| --- | --- | --- | --- | --- |
| I2C SDA | GPIO21 (`I2C_SDA_PIN`) | Bidirectional (open-drain) | 3.3 V on the ESP32 side | Project default I2C pins |
| I2C SCL | GPIO22 (`I2C_SCL_PIN`) | Output from ESP32 (open-drain; bus is bidirectional) | 3.3 V on the ESP32 side | |
| DAC | address `0x59` (`DAC_I2C_ADDRESS`) | I2C device | ESP32 side 3.3 V; module pull-up voltage unverified | Verify against the real module |
| CPU gauge | DAC channel 0 (`CPU_OUTPUT_CHANNEL`) | DAC output | Configured 0–5 V (module output unverified) | `resmon/cpu` |
| Memory gauge | DAC channel 1 (`MEM_OUTPUT_CHANNEL`) | DAC output | Configured 0–5 V (module output unverified) | `resmon/mem` |
| BOOT button | GPIO0 (`BOOT_BUTTON_PIN`) | Input | 3.3 V | On-board button, no extra wiring (assumed from the standard ESP32 dev-board design; not yet checked on this board) |

The firmware quantises each percentage to 256 steps (0–255) and scales that to the
GP8413's 15-bit code (0–32767), so 100 % is the top of the configured 0–5 V range. The
outputs are refreshed every second and on every valid message.

Pins that are deliberately not used for peripherals: GPIO1/GPIO3 (USB serial), the
boot-strapping pins GPIO0, GPIO2, GPIO12 and GPIO15 (except the existing BOOT button,
below), and GPIO34–39 as outputs (they are input-only). The ESP32's internal DAC
(GPIO25/26) is unused.

### BOOT button (GPIO0)

GPIO0 is a boot-strapping pin, so its use is limited:

- The firmware only reads the board's existing BOOT button; nothing external is
  connected. The pin is configured as `INPUT_PULLUP` and never driven.
- It is read only after boot, from the main loop, with a 50 ms debounce. Holding it for
  5–15 s and releasing it re-opens Wi-Fi pairing
  ([details](provisioning.md#re-pairing-and-changing-networks)). A button already held
  when the firmware starts is ignored until released.
- Holding BOOT while the board resets or powers up enters the ESP32's ROM download mode
  instead of running the firmware. That is the normal flashing behaviour.
- On typical dev boards the USB-UART bridge's DTR/RTS lines can pull GPIO0 low (that is
  how auto-flashing works). A serial tool that opens the port after boot with **only
  DTR asserted** and closes it 5–15 s later looks exactly like the BOOT gesture and
  triggers re-pairing. Use tools that set both DTR and RTS, or neither; the Windows
  pairing client sets neither. Not yet verified on this board.
- Some boards have no BOOT button; the board used on the bench is one of them. There, a
  jumper wire from GPIO0 to GND does the same job. To flash, fit the jumper, run the
  upload, then remove it and press RESET (an upload that fails with `Wrong boot mode
  detected (0x13)` needs this). To re-pair, fit the jumper for 5–15 s while the
  firmware is running, then remove it (not yet tested). Never connect GPIO0 to anything
  but GND.

## Connections

Rows marked unverified are design intent, not tested wiring.

| Component | ESP32 connection | Direction | Voltage domain | Power | Protection/conditioning | Firmware configuration | Validation |
| --- | --- | --- | --- | --- | --- | --- | --- |
| GP8413-compatible I2C DAC (exact module unverified) | I2C: SDA GPIO21, SCL GPIO22 (carrier I2C header; exact label unverified) | SDA bidirectional; SCL output from ESP32 (open-drain; bus is bidirectional); analogue outputs | ESP32 side 3.3 V; module pull-up voltage unverified; outputs configured 0–5 V | Unverified: module supply pin, allowed voltage and GND connection | Unverified: pull-ups, output loading | `DAC_I2C_ADDRESS = 0x59`, `CPU_OUTPUT_CHANNEL = 0`, `MEM_OUTPUT_CHANNEL = 1` | Bench: the firmware finds it at `0x59` (`DAC initialized at 0x59` in the serial log). Supply, pull-up voltage and output loading not checked |
| CPU gauge (panel voltmeter) | DAC channel 0 | DAC output → gauge input | Unverified: gauge input requirements | Unverified | Unverified: current limiting, buffering, scaling or driver if needed | `resmon/cpu`, 0–100 % (out-of-range values are ignored) | Bench: the needle follows live values from the daemon. Scale accuracy not checked |
| Memory gauge (panel voltmeter) | DAC channel 1 | DAC output → gauge input | Unverified: gauge input requirements | Unverified | Unverified: current limiting, buffering, scaling or driver if needed | `resmon/mem`, 0–100 % (out-of-range values are ignored) | Bench: the needle follows live values from the daemon. Scale accuracy not checked |
| On-board BOOT push-button (ESP32-WROOM-32 dev board; board revision unverified) | GPIO0, on the board; no header wiring | Input | 3.3 V (button pulls GPIO0 to GND; assumed from the standard ESP32 dev-board design, not yet checked on this board) | Board 3.3 V and GND (assumed) | Internal pull-up (`INPUT_PULLUP`); any on-board pull-up unverified; 50 ms firmware debounce | `BOOT_BUTTON_PIN = 0`, `BOOT_BUTTON_ACTIVE_LOW = true`, `BOOT_BUTTON_DEBOUNCE_MS = 50`, `BOOT_BUTTON_MIN_HOLD_MS = 5000`, `BOOT_BUTTON_MAX_HOLD_MS = 15000` | Unverified: hold-and-release and the auto-program interaction not bench-tested. The bench board has no BOOT button; see [BOOT button](#boot-button-gpio0) for the GPIO0 jumper |
| Voltmeter backlights | None | Power only | Planned 12 V rail (backlight rating unverified) | Boost converter output; converter input source undecided and unverified | Unverified: polarity, current draw, switch/fuse, shared ground | None | Unverified load test |

When you wire or change a connection, update this table with the same fields and say
how you tested it.

## Mechanical layout

- Mount the ESP32 carrier on standoffs separately from the breadboard; it already
  exposes GPIO, power and I2C headers. Leave enough clearance below the board that solder joints and
  header pins cannot touch the enclosure floor.
- Keep the PCB antenna area clear of wire bundles, metal gauge bodies, other PCBs and
  conductive enclosure parts. Bluetooth pairing uses the same antenna as Wi-Fi.
- Keep USB-C reachable from outside for power, flashing and serial diagnostics.
- Keep the BOOT and EN/RESET buttons reachable. BOOT is also how users re-pair the
  device, so a closed enclosure needs an actuator or another documented way to press
  it.
- Keep the breadboard removable while circuit values change; move proven circuits to
  perfboard or a PCB for the final build.
- Route low-level analogue wiring away from USB and power wiring, keep it short with a
  small service loop, and use labelled detachable connectors.

## Measurements needed before enclosure CAD

Record these in millimetres, measured on the real parts; photo estimates are not good
enough for final geometry:

- Carrier width, length, height, hole diameter, hole spacing and hole-to-edge offsets
  (confirm M3 fits).
- USB-C opening position, plug clearance and cable bend space.
- Header heights and BOOT/EN button clearances.
- ESP32 antenna keep-out area.
- Breadboard dimensions and mounting method.
- DAC module dimensions, connector clearance and mounting.
- Boost converter dimensions, wire exit direction, heat clearance and mounting.
- Gauge bezel diameter, body depth, terminal layout and cable clearance.
- Wall thickness, lid overlap and fastening method.

Open hardware decisions are listed in the [roadmap](roadmap.md#open-hardware-decisions).
