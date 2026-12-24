# CAN translator: design

A small module that sits between two CAN buses in a car and rewrites the messages that pass
through it. The typical job is a gearbox or engine swap: the new unit speaks one set of
messages, the car speaks another, and the module translates in both directions.

```
   car side                                           swapped unit
  CAN bus A  <-->  [ transceiver | CH32V307 | transceiver ]  <-->  CAN bus B
                              |
                             USB  <-->  PC tool (cantr)
```

Every frame received on one bus is either passed to the other bus unchanged, dropped, or
rewritten by a rule. The module can also build its own frames on a timer from values it
has picked out of other frames.

## Decisions

Items marked **(Claude)** were decided by Claude without asking. Overrule any of them.

| # | Decision | Why |
|---|----------|-----|
| 1 | MCU is the **CH32V307RCT6** (LQFP64). **(Claude)** | Two buses need two CAN controllers plus USB. The V203C8 has one. The V305/307 have two. The V307RC has more stock at JLC (1,611) than the V305RB (729) and twice the flash and RAM for 45 cents. |
| 2 | **Classic CAN only**, up to 1 Mbit/s, 11-bit and 29-bit IDs. **(Claude)** | No CH32 part has two CAN FD controllers. See "Limits". |
| 3 | An **8 MHz crystal** is fitted. **(Claude)** | The internal oscillator is only good to 1.6 % over 0 to 70 C. CAN needs better than about 0.5 % at both ends, and USB needs 0.25 %. A car goes well outside 0 to 70 C. |
| 4 | Transceivers are **TJA1051T/3** (5 V supply, 3.3 V logic). **(Claude)** | Automotive part, bus pins survive shorts to battery (-58 to +58 V), 140,000 in stock. Its S pin gives a hardware listen-only mode. |
| 5 | The S pins are **pulled high**, so the module cannot transmit until firmware says so. **(Claude)** | A module in reset, crashed or with no valid configuration must not disturb the car's bus. |
| 6 | Supply range **6 to 36 V** through a 60 V buck regulator (LMR16006), with reverse-polarity and load-dump protection. **(Claude)** | Works on 12 V and 24 V vehicles. |
| 7 | The board also runs from **USB alone**. **(Claude)** | It can be programmed on the bench with no 12 V supply. |
| 8 | Main connector is a **12-way sealed automotive header**, Amphenol ATM13-12PA (fits Deutsch DTM plugs), board-mounted, right angle, with a sealing flange. | Asked for by the owner: locking, waterproof, board-mounted, right angle, for a 3D-printed enclosure. **(Claude)** chose this part: its flange seals against the inside of an enclosure wall, DTM plugs and crimp contacts are easy to buy, and 7.5 A per pin is plenty. It is not a JLC part, so it is soldered by hand. |
| 8a | **USB is also on two pins of the main connector.** **(Claude)** | A sealed enclosure hides the USB-C socket. With D+ and D- on the 12-way plug the module can be reprogrammed and monitored in the car without opening it. The supply pass-through pins of the first draft were given up for this. Two resistors disconnect it if it is not wanted. |
| 8b | The whole repository is **GPL-3.0-or-later**. **(Claude)** | The owner asked for a public repository without naming a licence. The GUI is adapted from the owner's GPL programs, so the rest was given the same licence. The owner can change it. |
| 9 | Two **0 to 18 V inputs** and two **low-side switched outputs** are on the board. **(Claude)** | Gearbox swaps usually need a reverse-lamp or start-inhibit output, or a switch input. They cost little and rules can read and drive them. |
| 10 | Bus termination (120 ohm) is switched per bus by a DIP switch. **(Claude)** | When the module replaces a node that held a terminator, that side needs one. |
| 11 | USB is a **CDC serial port**. **(Claude)** | No driver needed on Windows 10+, Linux or macOS. |
| 12 | Rules are written as a **text file**, compiled on the PC to a small program, and run on the module by a tiny interpreter. **(Claude)** | Fixed tables cannot cover checksums, counters and scaling in general. A small language can. The same interpreter runs on the PC, so a configuration can be tested against a recorded log before it goes in the car. |
| 13 | The PC tool is a **command-line program** first (`cantr`). A GUI comes later. **(Claude)** | The command-line tool is needed anyway for testing and it can be finished and proven sooner. |

## What was taken from the CITM project

The owner asked for the CITM project to be considered. This was read as BX Project's
"CAN In The Middle" adapter (github.com/BXProject/CITM02, GPL): an Arduino Pro Mini with
two MCP2515 + TJA1050 shields on a carrier board, fitted in a short harness between one
module and the car's loom. Its sketch forwards every frame both ways and has one rewrite
compiled in: on ID 0x400, when byte 0 is 1, byte 1 (vehicle type) is replaced so a Land
Rover infotainment screen believes it is in a different model. If a different CITM
project was meant, this section needs redoing.

What it does well, and this design keeps:

- **Fit in a harness between one module and the loom.** One 12-way plug carries supply,
  both buses, the inputs and the outputs, with each pair in neighbouring cavities.
- **Forward everything by default.** A new configuration starts as a transparent bridge
  and rules are added one message at a time.
- **Show which side a message comes from.** This is how you find out which node owns
  which message before you write any rule. `cantr monitor` prints every frame with the
  bus it arrived on, and `cantr monitor --ids` gives a table of IDs per side with their
  rate and which bytes change.
- **Body and infotainment buses, not just powertrain.** CITM02 runs at 125 kbit/s. This
  design takes any bit rate from 50 kbit/s to 1 Mbit/s, set per bus, so the two sides
  can also run at different speeds.
- **Multiplexed messages.** The 0x400 rewrite only applies when byte 0 is 1. The rule
  language has `if`, so that is three lines. It is `examples/citm02_vehicle_type.ctr`
  and it is one of the regression tests.

What it does badly, and this design fixes:

| CITM02 | This design |
|--------|-------------|
| A rule change means editing C and reflashing. | Rules are a text file sent over USB. |
| Extended (29-bit) frames are re-sent as standard frames. | The frame type is kept unless a rule changes it. |
| The MCP2515 holds two frames and is polled over SPI, so a busy bus loses frames silently. | Interrupt-driven receive into a 256-frame queue; every lost frame is counted and reported. |
| Serial printing at 115200 baud stalls forwarding. | Monitoring goes over USB from a separate queue and is dropped first if the PC is slow. Forwarding never waits for it. |
| 7805 regulator, no input protection, bare boards. | Buck regulator, reverse and load-dump protection, bus TVS. |
| Transmits whatever state the firmware is in. | Listen-only until a checked configuration is running. |
| No termination on the board. | Switched 120 ohm per bus. |

One thing neither does: when the translator is unpowered or unconfigured, the module
behind it is cut off from the car. A bypass relay that joins the two buses when the
translator is off would fix that, but it would also join them during a fault, which is
the wrong thing when the two sides speak different messages. It is left out.

## Limits (read this before relying on it)

- **No CAN FD.** If either bus carries CAN FD frames, this board cannot be used on it: a
  classic controller sees FD frames as errors and will disturb the bus. Most cars before
  about 2018, and most gearboxes people swap (ZF 6HP/8HP, 6L80, DSG, 722.x), use classic
  CAN at 500 kbit/s. A CAN FD version would need a different MCU family or two external
  MCP2518FD controllers.
- **No single-wire or low-speed fault-tolerant CAN.** The transceivers are high-speed CAN
  (ISO 11898-2) only. GM single-wire (33.3 kbit/s) and the old fault-tolerant body buses
  need a different transceiver.
- **Latency.** A forwarded frame is delayed by one whole frame time plus processing, about
  0.3 ms at 500 kbit/s. Units that check message timing to the millisecond will not notice.
  Units that check that a reply arrives inside the same frame slot do not exist on CAN.
- **Checksums you do not know cannot be rewritten.** If a message carries a manufacturer
  checksum and you change a byte, you must recompute the checksum. The language has XOR,
  sum and CRC-8 with any polynomial. Secured messages (AUTOSAR SecOC with a key) cannot
  be forged.
- **This is not a safety-rated device.** It sits in the powertrain bus of a road vehicle.
  It is built to fail silent (see "Failure behaviour") but it has no redundancy.
- **Nothing here has run on hardware yet.** The rule engine and the PC tool are tested on
  the PC. The firmware compiles. The board is laid out but not built.

## Hardware

| Block | Part | Notes |
|-------|------|-------|
| MCU | CH32V307RCT6 | 96 MHz from 8 MHz crystal, 256 KB flash, 64 KB RAM |
| CAN A | TJA1051T/3 on CAN1 | PB8 RX, PB9 TX (remap), S pin on a GPIO, pulled high |
| CAN B | TJA1051T/3 on CAN2 | PB12 RX, PB13 TX, S pin on a GPIO, pulled high |
| Bus protection | CAN TVS pair per bus | at the connector |
| Termination | 120 ohm per bus | DIP switch |
| Main connector | Amphenol ATM13-12PA, 12-way sealed | supply, both buses, inputs, outputs, USB. Pinout in `hw/SPEC.md` |
| USB | USB-C, full speed, PA11/PA12 | ESD array, 5.1 k on CC1/CC2 |
| USB on the main connector | same D+ / D- pair, pins 6 and 7 | own ESD array, two 22 ohm resistors that can be removed |
| Supply | fuse, reverse diode, TVS, LMR16006 to 5.27 V | then a Schottky to the 5 V rail |
| USB power | VBUS through a Schottky to the 5 V rail | |
| 3.3 V | low-dropout regulator from the 5 V rail | |
| Inputs | 2, divider 100 k / 22 k, clamp, filter | ADC pins; 0 to 18 V |
| Supply sense | same divider from the protected supply | ADC pin |
| Outputs | 2 low-side N-FETs, 60 V | flyback diode to the supply |
| LEDs | power, status, bus A, bus B | |
| Buttons | BOOT0, reset | hold BOOT0 while plugging USB for the factory bootloader |
| Debug | 5-pin header: 3V3, SWDIO, SWCLK, GND, NRST | for a WCH-LinkE |

The pin map the board was built with is in `hw/pinmap.json`. The firmware's `board.h` is
written from it.

## Failure behaviour

- At reset both transceivers are in listen-only mode (S pins pulled high).
- With no valid configuration in flash the module stays listen-only and forwards nothing.
- A configuration is stored with a CRC and is checked completely before it is used: every
  jump, every variable index and the stack depth of every rule. A corrupt or hostile
  configuration cannot crash the interpreter.
- The rule language has no loops, so every rule finishes in a bounded time.
- An independent watchdog resets the MCU if the main loop stops.
- If a bus goes bus-off the controller recovers by itself and the event is counted.
- If the transmit queue for a bus fills, new frames for that bus are dropped and counted.
- If nothing can be sent on a bus for 50 ms (nobody acknowledging, or a wiring fault),
  everything waiting for that bus is thrown away and counted. A unit that powers up late
  does not get a burst of old messages.

## Firmware structure

```
core/     portable C, no hardware access: config format, checker, interpreter, USB protocol
host/     PC tool: compiler for the rule language, simulator, serial link
fw/ch32/  CH32V307 port: CAN drivers, USB CDC, flash storage, board pins
tests/    rule files with recorded input and expected output
```

`core/` is compiled into both the firmware and the PC tool. The PC tool's `sim` command
runs the same interpreter the module runs.

## Open points

1. Enclosure: the owner prints it. The wall cutout and flange screw positions are on
   sheet 2 of the connector drawing. The connector footprint has not been checked against
   a real part.
2. USB through the main connector (decision 8a) is untested, like the rest of the board.
   The USB-C socket and the J1 pins share one D+ / D- pair, which leaves a short unused
   branch on the pair whichever is in use. That is normally harmless at 12 Mbit/s.
3. Whether the factory USB bootloader answers on PA11/PA12. WCH's evaluation board manual
   says it does. If it does not, firmware is loaded through the debug header.
4. Bring-up on real hardware: nothing has been run on a chip.
