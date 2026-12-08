# Hardware

The ESP32 receives CPU and memory percentages over MQTT and drives two analogue gauges
through an external two-channel DAC (digital-to-analogue converter: it turns a number
into a voltage). The DAC talks to the ESP32 over I2C, a two-wire bus with a data line
(SDA) and a clock line (SCL). The hardware is a prototype. On the bench, the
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
| Two analogue panel voltmeters | Working on the bench | Connected to the DAC outputs; the needles follow live values. A 0–5 V DC panel voltmeter matches the firmware's 0–5 V DAC range in scale. Not yet verified: the gauges' input requirements, the DAC's drive capability and loading, and the rating of the planned 12 V backlights. |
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
- **Check the DAC's I2C pull-ups before connecting it.** I2C lines idle high through
  pull-up resistors on the module, so the lines sit at whatever voltage those resistors
  connect to. GPIO21 and GPIO22 are 3.3 V only and are damaged by 5 V. To check:
  1. With USB unplugged, connect only the module's supply pin (VCC) and GND, to the
     supply you plan to use for it (the carrier's 3.3 V or 5 V header; check the
     module's rated supply voltage first). Leave SDA and SCL unconnected.
  2. Plug in USB, then measure SDA to GND and SCL to GND with a multimeter.
  3. About 3.3 V: safe to connect. About 5 V: do not connect it directly; put a level
     shifter (a small board that translates between 3.3 V and 5 V signals) between the
     module and the ESP32. About 0 V: the module has no pull-ups of its own; don't
     guess, open an issue.
  4. Unplug USB again before you connect SDA and SCL.
- **The DAC's 0–5 V range is an output domain** (DAC → gauges), not an ESP32 input.
- **Wire with the power off.** Unplug USB and any other supply (for example the
  backlight converter) before you connect or change anything.
- **Missing hardware is fine.** If no DAC answers at startup, the firmware logs
  `DAC not found at 0x59; running without external DAC` and keeps running without
  writing outputs. The DAC is only looked for at startup, so after connecting it, press
  EN/RESET.

## Power

| Rail | Source | Loads | Status |
| --- | --- | --- | --- |
| 5 V / USB | USB-C | ESP32 board and carrier | Confirmed for development; keep USB-C reachable for flashing and serial. Current draw not measured ([modem sleep is off](firmware.md#wi-fi-and-reconnects)) |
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
| I2C SCL | GPIO22 (`I2C_SCL_PIN`) | Bidirectional (open-drain) | 3.3 V on the ESP32 side | |
| DAC | address `0x59` (`DAC_I2C_ADDRESS`) | I2C device | ESP32 side 3.3 V; module pull-up voltage unverified | Verify against the real module |
| CPU gauge | DAC channel 0 (`CPU_OUTPUT_CHANNEL`) | DAC output | Configured 0–5 V (module output unverified) | `resmon/cpu` |
| Memory gauge | DAC channel 1 (`MEM_OUTPUT_CHANNEL`) | DAC output | Configured 0–5 V (module output unverified) | `resmon/mem` |
| BOOT button, or a GPIO0 → GND jumper | GPIO0 (`BOOT_BUTTON_PIN`) | Input | 3.3 V | The on-board button on most dev boards; boards without one use a jumper ([below](#boot-button-gpio0)) |

Open-drain means a chip can only pull an I2C line low; the pull-up resistors pull it
high again. That is why the pull-up voltage decides the voltage on the ESP32's pins.
How percentages become DAC codes is described in [firmware.md](firmware.md#outputs).

Pins that are deliberately not used for peripherals: GPIO1/GPIO3 (USB serial), the
boot-strapping pins GPIO0, GPIO2, GPIO12 and GPIO15 (except the BOOT button, below),
and GPIO34–39 as outputs (they are input-only). The ESP32's internal DAC
(GPIO25/26) is unused.

### BOOT button (GPIO0)

GPIO0 is a boot-strapping pin: its level at the moment the chip resets decides whether
the ESP32 runs the firmware (high) or waits to be flashed (low). So its use is limited:

- The firmware only reads the pin. Nothing is wired to GPIO0 permanently; the only
  external connection is a temporary jumper to GND on boards without a BOOT button
  (below). The pin is configured as `INPUT_PULLUP` and never driven.
- It is read only after boot, from the main loop, with a 50 ms debounce. Holding it for
  5–15 s and releasing it re-opens Wi-Fi pairing
  ([details](provisioning.md#re-pairing-and-changing-networks)). A button already held
  when the firmware starts is ignored until released.
- Holding BOOT while the board resets or powers up enters the ESP32's download mode
  (it waits for new firmware over USB) instead of running the firmware. That is the
  normal flashing behaviour.
- DTR and RTS are control lines of the USB-serial adapter. On typical dev boards they
  can reset the chip and pull GPIO0 low, which is how upload tools put the board into
  download mode without anyone pressing a button.
- So a serial tool that opens the port with **only DTR asserted** and closes it 5–15 s
  later looks exactly like the BOOT gesture and triggers re-pairing. Tools that set both
  lines, or neither, are safe: `pio device monitor` sets both by default, and the
  Windows pairing client sets neither. This has not been checked on this board.
- Some boards have no BOOT button; the board used on the bench is one of them. There, a
  jumper wire from GPIO0 to GND does the same job. To flash, fit the jumper, run the
  upload, then remove it and press RESET (an upload that fails with `Wrong boot mode
  detected (0x13)` needs this). To re-pair, fit the jumper for 5–15 s while the
  firmware is running, then remove it (not yet tested). Never connect GPIO0 to anything
  but GND.

## Connections

A dash (—) means not yet verified. Rows without a bench result describe the intended
design, not tested wiring.

| Component | ESP32 connection | Direction | Voltage domain | Power | Protection/conditioning | Firmware configuration | Validation |
| --- | --- | --- | --- | --- | --- | --- | --- |
| GP8413-compatible I2C DAC (exact module not identified) | I2C: SDA GPIO21, SCL GPIO22 (carrier I2C header) | I2C, bidirectional (open-drain); two analogue outputs | ESP32 side 3.3 V; outputs set to 0–5 V; pull-up voltage — | Supply pin, voltage and GND — | Pull-ups and output loading — | `DAC_I2C_ADDRESS = 0x59`, `CPU_OUTPUT_CHANNEL = 0`, `MEM_OUTPUT_CHANNEL = 1` | Bench: found at `0x59` (`DAC initialized at 0x59` in the serial log) |
| CPU gauge (panel voltmeter) | DAC channel 0 | DAC output → gauge input | Gauge input requirements — | — | Current limiting, buffering or scaling, if needed — | `resmon/cpu`, 0–100 % (out-of-range values are ignored) | Bench: the needle follows live values; scale accuracy not checked |
| Memory gauge (panel voltmeter) | DAC channel 1 | DAC output → gauge input | Gauge input requirements — | — | Current limiting, buffering or scaling, if needed — | `resmon/mem`, 0–100 % (out-of-range values are ignored) | Bench: the needle follows live values; scale accuracy not checked |
| BOOT button (on-board), or a GPIO0 → GND jumper on boards without one | GPIO0 | Input | 3.3 V; the button or jumper pulls GPIO0 to GND | Board 3.3 V and GND | Internal pull-up (`INPUT_PULLUP`), 50 ms firmware debounce | `BOOT_BUTTON_PIN = 0`, `BOOT_BUTTON_ACTIVE_LOW = true`, `BOOT_BUTTON_DEBOUNCE_MS = 50`, `BOOT_BUTTON_MIN_HOLD_MS = 5000`, `BOOT_BUTTON_MAX_HOLD_MS = 15000` | Hold-and-release not yet tested. The bench board has no BOOT button; flashing with the jumper works |
| Voltmeter backlights | None | Power only | Planned 12 V rail; backlight rating — | Boost converter output; its 5 V source undecided | Polarity, current draw, switch/fuse and shared ground — | None | Load test not done |

When you change the wiring, update this table in the same change
([what to record](contributing.md#hardware-changes)).

## Mechanical layout

- Mount the ESP32 carrier on standoffs separately from the breadboard; it already
  exposes GPIO, power and I2C headers. Leave enough clearance below the board that solder joints and
  header pins cannot touch the enclosure floor.
- Keep the PCB antenna area clear of wire bundles, metal gauge bodies, other PCBs and
  conductive enclosure parts. Bluetooth pairing uses the same antenna as Wi-Fi.
- Keep USB-C reachable from outside for power, flashing and serial diagnostics.
- Keep the BOOT and EN/RESET buttons reachable (on a board without BOOT, the GPIO0 and
  GND header pins). BOOT is also how users re-pair the device, so a closed enclosure
  needs an actuator or another documented way to press it.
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
