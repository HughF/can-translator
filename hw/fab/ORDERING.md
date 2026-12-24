# Ordering from JLCPCB

Everything JLCPCB needs is in this directory. `make fab` in `hw/` rebuilds it from the
board and the schematic.

| File | Upload as |
|---|---|
| `can-gerbers.zip` | Gerber file (4 copper layers, mask, paste, silk, outline, plated and unplated drill) |
| `can-bom-jlc.csv` | BOM, when adding assembly |
| `can-cpl-jlc.csv` | CPL (pick-and-place), when adding assembly |
| `can-cpl-check.csv` | not uploaded: the parts whose rotation must be looked at, see below |
| `can-hand-solder.csv` | not uploaded: parts you fit yourself |

## Do these before ordering

1. **Check the J1 footprint against a real connector.** The Amphenol drawing marks its
   dimensions "for reference". Print the board 1:1 on paper and offer up an
   ATM13-12PA: twelve pins and both screw bosses must line up.
2. **Check every rotation in JLCPCB's placement preview.** The CPL has corrections
   applied from rotation tables, and they have never been proven on an order for this
   board. `can-cpl-check.csv` lists the 31 parts that have a pin 1 or a polarity. Look
   at each in the preview: diodes (cathode bar), LEDs, the SOT-23 parts, U1 to U8 (pin 1
   dot), Y1, L1, the USB-C socket, SW1. A wrong one is fixed by changing its rotation in
   the preview or in the CPL, not by changing the board.
3. **Run the stock check again**, because stock moves:
   `python3 ../../kicad-scripted-pcb/tools/jlc_check.py fab/can-bom-jlc.csv --boards 5`

Also read "Open points" in `../../docs/DESIGN.md`: no board has been built, and the
firmware has never run on a chip.

## PCB options

| Option | Value |
|---|---|
| Layers | 4 |
| Size | 78 x 64 mm |
| Thickness | 1.6 mm |
| Copper | 1 oz outer, 0.5 oz inner (the standard stack-up) |
| Impedance control | no |
| Surface finish | any; ENIG is kinder to the 0.5 mm pitch MCU, HASL is cheaper |
| Smallest track / gap | 0.2 mm / 0.15 mm |
| Smallest via | 0.6 mm pad, 0.3 mm hole |
| Plated slots | yes, in the USB-C socket (0.6 x 1.2 and 0.6 x 1.7 mm) |
| Castellated holes, edge plating, gold fingers | no |
| Remove order number | your choice; there is no "JLCJLCJLCJLC" marker on the silk |

## Assembly options

| Option | Value |
|---|---|
| Side | top only (every part is on the top) |
| Parts placed by JLCPCB | 89 placements, 41 BOM lines |
| Basic / Extended lines | 26 / 15 |
| Through-hole part in the BOM | J3, the 5-pin debug header. Delete its BOM line if you would sooner fit it yourself |
| Tooling holes | added by JLCPCB |

## Parts you fit yourself

- **J1**, Amphenol ATM13-12PA-BM03 (tin) or -BM01 (gold). Not a JLCPCB part. Solder it
  after the board comes back, with the two screws in from underneath first
  (4-20 thread-forming, 3.1 mm).
- For the harness: plug ATM06-12SA or Deutsch DTM06-12SA, wedge lock WM-12S, size-20
  socket contacts, sealing plugs for unused cavities.

## Stock and price on 2026-12-24

Every line was in stock for 5 boards. The three thinnest:

| Part | LCSC | In stock | Needed for 5 |
|---|---|---|---|
| D2 SMBJ33A | C224019 | 44 | 7 |
| C1, C2 2.2 uF 100 V | C170101 | 378 | 12 |
| U1 CH32V307RCT6 | C2988083 | 1042 | 5 |

Parts only, from JLCPCB's listed prices; boards, assembly, stencil and shipping are extra:

| Boards | Parts | Extended-part fees (15 x $3) | Total | Per board |
|---|---|---|---|---|
| 5 | $44.01 | $45.00 | $89.01 | $17.80 |
| 10 | $78.30 | $45.00 | $123.30 | $12.33 |

J1 is not in these figures.

## Extended parts

JLCPCB charges a $3 loading fee for each BOM line that is not in its Basic list. The
Basic list is small (351 parts on 2026-12-24, mostly resistors and capacitors), so the
whole list was read and every Extended line on this board compared with it.

Changed to Basic parts, with no change to the board's copper:

| Parts | Was | Now | Note |
|---|---|---|---|
| D1, D5, D14, D15 | SS110, 100 V 1 A | SS210 (C14996), 100 V 2 A | same SMA package |
| D12, D13 | BAT54S | BAV99 (C2500) | same SOT-23 pinning; clamps at 3.9 V instead of 3.6 V, with less leakage |
| D6, D8, D9 | yellow-green LED | white, KT-0603W (C2290) | resistors R11, R13, R14 now 220 ohm |
| D7 | yellow LED | red, KT-0603R (C2286) | |

Still Extended, 15 lines:

| Parts | Why |
|---|---|
| U1 MCU, U5 / U6 CAN transceivers, U4 / U8 USB protection, U2 buck regulator, J2 USB-C, SW1, F1, L1, D10 / D11 CAN protection, D2 33 V TVS | nothing of the kind is in the Basic list |
| Q1, Q2 (60 V, 2 A) | the Basic FETs are 30 V (AO3400A) or 115 mA (2N7002) |
| C1, C2 (2.2 uF 100 V) | Basic has 2.2 uF 50 V in the same size (C50254). It would save $3 but leaves little margin on a 24 V vehicle, and loses more capacitance under bias |
| C3 (100 nF 100 V 0603) | Basic has it only in 0805 (C28233): needs a footprint change |
| U3 (3.3 V regulator, SOT-23-5) | Basic has XC6206P332MR (C5446, 200 mA, 6 V maximum input) in SOT-23-3: needs a footprint change, and its input limit is close to the 5.27 V rail |
| J3 debug header | delete its BOM line and fit it yourself to save the fee |

D2's stock is thin (44). The same part number from another maker, C19077586, had 39,184
in stock; its datasheet has not been read.
