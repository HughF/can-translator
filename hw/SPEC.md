# Board specification (rev A)

Read `../docs/DESIGN.md` first. This file is the circuit the board must implement.
Values marked (check) must be confirmed against the part's own datasheet before use.

## Board

- 4 layers, 1.6 mm, JLC standard stack. F.Cu signal + power, In1 GND plane, In2 power
  (+3V3 with a +5V island as needed), B.Cu signal + GND pour.
- All parts on the top side. JLC assembly, parts in stock at JLC.
- Outline 78 x 64 mm, four M3 holes (3.2 mm) at the corners, 4 mm in.
- J1 (sealed header) centred on one edge, mating face outwards. USB-C on the opposite short edge. DIP switch,
  buttons, LEDs and the debug header reachable from the top.
- Passives 0603 unless power or voltage needs more. E12/E24 values only.

## J1: 12-way sealed automotive header, right angle, flanged

Amphenol ATM13-12PA-BM03 (tin contacts, no potting; -BM01 is the gold version). It is the
Amphenol equivalent of the Deutsch DTM series: 12 size-20 pins in two rows, 7.5 A each,
IP67 when mated, latching plug. The flange carries a seal and screws to the inside of an
enclosure wall, so the mating shroud passes out through a cutout and the board stays dry.
Not stocked by JLC: bought separately and soldered by hand.

Drawing: `datasheets/ATM13-12PA-BM01.pdf` (covers -BM01 to -BM04). Its note 7 says the
dimensions are for reference, so check the footprint against a real part before ordering
boards.

Footprint, seen from the component side with the mating face at the top:

- Two mounting holes, 3.43 mm, unplated, 17.78 mm apart. Take the line through them as
  y = 0 and the point midway between them as x = 0. Screws go in from under the board:
  4-20 thread-forming (3.1 mm), into bosses 10.9 mm deep. Keep copper and parts clear of
  a 7 mm circle round each hole on the bottom side for the screw head.
- Pin holes 1.2 mm (+0.2/-0), twelve. Columns at x = +10.5, +6.3, +2.1, -2.1, -6.3,
  -10.5 mm. Rows at y = 6.35 mm (pins 7 to 12) and y = 12.70 mm (pins 1 to 6), both
  measured away from the mating face.
- Pin 1 is at x = +10.5 in the far row, pin 6 at x = -10.5. Pin 12 is in front of pin 1
  and pin 7 in front of pin 6.
- The flange's sealing face is 10.2 mm in front of the mounting holes. The flange is
  61 x 33.1 mm and its lower edge is 1.5 mm above the board, so it does not foul the
  board. Board edge: 5.0 mm in front of the mounting holes.
- The body reaches about 15.1 mm behind the mounting holes and is about 40 mm wide.

Mating plug: ATM06-12SA or Deutsch DTM06-12SA, with wedge lock WM-12S, size-20 socket
contacts and sealing plugs for unused cavities. Enclosure wall cutout and the four flange
screw positions are on sheet 2 of the drawing.

Each column of the connector holds one pair, so each pair sits in two cavities one above
the other.

| Pin | Net | Pin | Net | Note |
|-----|-----|-----|-----|------|
| 1 | VIN | 12 | GND | 6 to 36 V from the car |
| 2 | CANA_H | 11 | CANA_L | car side |
| 3 | CANB_H | 10 | CANB_L | swapped-unit side |
| 4 | IN1 | 9 | IN2 | 0 to 18 V inputs |
| 5 | OUT1 | 8 | OUT2 | low-side switches |
| 6 | USB_DP | 7 | USB_DM | USB for programming with the enclosure closed |

USB on J1: pins 6 and 7 join the same D+ / D- pair as the USB-C socket, so a programming
lead (USB cable to a 12-way plug: D+, D-, ground to pin 12) reaches the module without
opening the enclosure. The module must be powered from VIN when used this way; a USB
cable's 5 V is not brought in through J1. Each line goes J1 pin -> its own USBLC6-2SC6
channel (U8, close to J1, VBUS pin of the part to +5V) -> 22 ohm series resistor (R40,
R41) -> the D+ / D- pair. Removing R40 and R41 disconnects J1 from USB completely. Use
only one of the two USB routes at a time.

There is no supply pass-through pin: power for the unit behind the translator is spliced
in the harness.

## Supply

- VIN -> F1 resettable fuse 500 mA hold, 60 V -> D1 series Schottky (>= 60 V, >= 1 A)
  -> VPROT. TVS D2 from VPROT to GND: SMBJ33A class (33 V stand-off, clamps under 60 V).
- VPROT -> U2 LMR16006XDDCR (C87080) buck. Output set to 5.27 V: FB divider 30 k / 5.1 k
  (not 5.5 V: tolerance could take +5V above the TJA1051T/3's 5.5 V VCC maximum)
  (Vref 0.765 V, check). Inductor, catch diode, bootstrap capacitor and input/output
  capacitors from the LMR16006 datasheet for 36 V in, 5.27 V out, 0.3 A (check). Input
  capacitors rated 100 V. EN tied so the regulator starts above about 5.5 V in.
- Buck output -> Schottky D3 -> +5V. USB VBUS -> Schottky D4 -> +5V. Low-drop Schottkys
  (B5819W class or better).
- +5V -> U3 3.3 V LDO, >= 300 mA, dropout under 0.4 V at 150 mA -> +3V3.
- VSENSE: VPROT through 100 k / 10 k to an ADC pin, 100 nF across the 10 k (full scale 36.3 V).

## MCU: U1 CH32V307RCT6 (C2988083), LQFP64M

Datasheet text: `../docs/datasheets/CH32V303_305_307_317_DS_V3.9.txt` (pin table from
"Table 3-1"; LQFP64M is the fifth pin-number column). Follow its power-pin and decoupling
guidance for every VDD/VIO/VDDA/VBAT pin. Fixed pins:

| Function | Pin |
|----------|-----|
| CAN1 RX / TX (bus A) | PB8 / PB9 |
| CAN2 RX / TX (bus B) | PB12 / PB13 |
| USB D- / D+ | PA11 / PA12 |
| SWDIO / SWCLK | PA13 / PA14 |
| HSE | OSC_IN / OSC_OUT, 8 MHz 3225 crystal, load capacitors to suit its CL (check) |
| IN1, IN2, VSENSE | three ADC-capable pins, PA0 / PA1 / PA2 preferred |
| BOOT0 | 10 k to GND, push button to +3V3 |
| BOOT1 / PB2 | 10 k to GND |
| NRST | 10 k to +3V3, 100 nF to GND, push button to GND |
| Debug UART TX | PA9 to a test pad |

Free choice from the remaining GPIO, whatever routes best: CANA_S, CANB_S, OUT1, OUT2,
LED_STATUS, LED_A, LED_B. Do not use PB6/PB7 (kept free for USB high speed), PA10
(UART RX test pad), PA15/PB3/PB4.

Write the final map to `pinmap.json` as `{"NET": "Pxn", ...}` for every MCU signal.

## CAN (twice: A on CAN1, B on CAN2)

- TJA1051T/3 (C38695): VCC = +5V, VIO = +3V3, 100 nF on each. TXD/RXD to the MCU.
- S pin: 10 k pull-up to +3V3 and to the MCU pin (high = listen-only).
- CANH/CANL to J1 with a CAN TVS pair close to J1 (PESD2CAN or NUP2105L class, SOT-23,
  >= 24 V stand-off).
- Termination: 120 ohm 1206 in series with one pole of SW1 (2-pole DIP), across H and L.

## USB-C (J2)

16-pin USB 2.0 receptacle. CC1 and CC2 each 5.1 k to GND. D+/D- through a USBLC6-2SC6
class ESD array to PA12/PA11, routed as a pair. Shield to GND through 1 M parallel 4.7 nF.

## Inputs IN1, IN2

J1 pin -> 100 k -> node -> 22 k to GND, 100 nF to GND, BAV99 clamp to +3V3 and GND (silicon diodes: the node can reach 3.9 V, and the 100 k series resistor keeps the current into the MCU pin under 0.4 mA against its 5 mA limit) ->
ADC pin.

## Outputs OUT1, OUT2

Logic-level N-FET, Vds >= 60 V, Id >= 2 A, SOT-23 (or SOT-23-3L), Rds(on) specified at
Vgs = 2.5 V or 3.3 V. Gate: 100 ohm from the MCU pin, 100 k to GND. Drain to J1. Flyback
Schottky (>= 60 V, 1 A) from drain to VPROT.

## Indicators, debug

- LEDs 0603: PWR (white, on +3V3), STATUS (red), A (white), B (white). White and red are the
  only 0603 colours in JLCPCB's Basic list. 220 ohm for white, 1 k for red.
  MCU drives the cathode side low to light.
- J3 debug: 1x5 2.54 mm header: +3V3, SWDIO, SWCLK, GND, NRST.
- Test pads: +5V, +3V3, GND, VPROT, UART TX (PA9), UART RX (PA10).

## Silk

Pin names and numbers for J1 on the top side, behind the connector body, switch positions labelled "TERM A" / "TERM B",
buttons "BOOT" / "RESET", LEDs named, board name "CAN TRANSLATOR rev A".
