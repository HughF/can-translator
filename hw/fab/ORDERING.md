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
| Parts placed by JLCPCB | 89 placements, 40 BOM lines |
| Basic / Extended lines | 21 / 19 |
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

| Boards | Parts | Extended-part fees (19 x $3) | Total | Per board |
|---|---|---|---|---|
| 5 | $43.73 | $57.00 | $100.73 | $20.15 |
| 10 | $77.75 | $57.00 | $134.75 | $13.48 |

J1 is not in these figures.
