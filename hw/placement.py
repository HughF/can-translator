"""Footprint placement: ref -> (x, y, rot[, side]) in KiCad mm (y down).

The board is 78 x 64 mm with its top-left corner at (X0, Y0); at() takes board-relative mm.

Placed by function: the J1 sealed header on the left edge (mating face off the board), USB-C on the
right edge, the supply chain along the top, each J1 column's protection behind its pins (CAN A,
CAN B, inputs, USB, outputs from top to bottom, x >= 25.8 to leave room for the J1 pin names),
the MCU right of centre with the LEDs under its port pins and the buttons above it.
"""
X0, Y0 = 100.0, 60.0
W, H = 78.0, 64.0
P = {}


def at(ref, x, y, rot=0, side='F'):
    P[ref] = (round(X0 + x, 3), round(Y0 + y, 3), rot, side)


# mechanics
for r, (x, y) in zip(('H1', 'H2', 'H3', 'H4'), ((4, 4), (W - 4, 4), (4, H - 4), (W - 4, H - 4))):
    at(r, x, y)
at('FID1', 10.5, 2.0)
at('FID2', W - 2.5, 52.0)
at('FID3', 10.5, 62.0)

# J1: footprint origin 5 mm in from the left edge (the edge is at footprint y = -5), turned 90
# degrees so the mating face points left and the pin 1 / 12 column is at the top.
# Pins 7..12 land at x = 11.35, pins 1..6 at x = 17.7; columns y = 21.5 .. 42.5.
at('J1', 5.0, 32.0, 90)

# input protection, along the top
at('F1', 15.5, 6.0)
at('D1', 23.0, 6.0, 180)        # anode (fuse) left, cathode (VPROT) right
at('D2', 30.6, 6.0)             # cathode (VPROT) left
at('TP1', 25.5, 11.5)

# buck. U2 turned so SW, VIN, EN are on top and CB, GND, FB below. The input capacitors stand
# above VIN and the catch diode to their left, so VIN -> C3 -> D5 -> SW closes on top copper.
at('U2', 48.0, 13.0, 90)
at('C3', 48.0, 9.45, 90)        # VIN pad bottom, GND pad top
at('C1', 51.0, 8.7, 90)
at('C2', 53.5, 8.7, 90)
at('D5', 44.5, 10.4, 90)        # cathode (SW) bottom, anode (GND) top
at('C4', 44.7, 15.4, 180)       # bootstrap, CB right, SW left
at('L1', 39.0, 12.0, 180)       # SW right, VBUCK left
at('C6', 34.2, 11.0, 90)        # VBUCK pad bottom, GND pad top
at('C5', 31.7, 11.0, 90)
at('D3', 31.5, 15.2)            # cathode (+5V) left, anode (VBUCK) right
at('R2', 51.2, 13.2, 270)       # EN top, GND bottom
at('R1', 53.0, 13.2, 90)        # VPROT bottom, EN top
at('R4', 50.6, 16.2, 270)       # FB top, GND bottom
at('R3', 52.4, 16.2, 90)        # VBUCK bottom, FB top

# 3.3 V LDO and supply test pads
at('C7', 59.0, 11.5, 270)
at('U3', 62.0, 11.5)
at('C8', 65.2, 11.5, 270)
at('TP2', 58.5, 16.0)
at('TP4', 62.0, 16.0)
at('TP3', 65.5, 16.0)

# CAN A and CAN B: TVS behind the pins, termination resistor, DIP switch, transceivers
at('D10', 28.0, 19.8, 180)
at('R17', 27.9, 24.0)           # CANH left, TERMA right
at('C22', 31.3, 18.0, 90)
at('R15', 31.3, 21.2, 90)
at('U5', 36.0, 19.5, 180)
at('C21', 40.6, 19.5, 270)
at('SW1', 36.0, 26.5)           # TERM A top, TERM B bottom
at('D11', 28.0, 32.5, 180)
at('R18', 27.9, 28.7)
at('C24', 31.3, 31.8, 90)
at('R16', 31.3, 35.2, 90)
at('U6', 36.0, 33.5, 180)
at('C23', 40.6, 33.5, 270)
at('C9', 40.9, 37.2, 270)

# inputs: one row each
for rs, d, c, rd, y in (('R19', 'D12', 'C25', 'R20', 38.6), ('R21', 'D13', 'C26', 'R22', 42.4)):
    at(rs, 28.0, y)             # J1 side left
    at(d, 31.7, y)
    at(c, 35.3, y)
    at(rd, 38.5, y)

# USB on J1: ESD array behind pins 6 / 7, series resistors at the main pair near the MCU
at('U8', 28.0, 46.0, 180)       # J1 side (pins 4, 5, 6) left
at('R41', 63.5, 36.0, 90)       # USB_DM top, USB_JR_DM bottom
at('R40', 65.2, 36.0, 90)       # USB_DP top, USB_JR_DP bottom

# outputs: one row each
for q, d, rg, rp, y in (('Q1', 'D14', 'R23', 'R24', 50.0), ('Q2', 'D15', 'R25', 'R26', 54.5)):
    at(q, 28.0, y, 180)         # drain left, towards J1
    at(d, 33.8, y, 180)         # anode (drain) left, cathode (VPROT) right
    at(rg, 39.0, y)
    at(rp, 42.0, y)

# buttons above the MCU, debug header beside them
at('SW3', 47.0, 21.2)
at('SW2', 56.0, 21.2)
at('J3', 63.0, 21.2, 90)        # pin 1 (+3V3) left

# MCU and its decoupling
at('U1', 56.0, 34.0)
at('C13', 47.5, 29.0, 180)      # VBAT pin 1
at('C14', 47.4, 36.3, 180)      # VDDA pin 13
at('C19', 47.4, 38.0, 180)
at('C15', 53.3, 42.4, 270)      # VDD_4 pin 19
at('C16', 59.8, 42.4, 270)      # VIO_1 pin 32
at('C17', 64.5, 29.8)           # VDD_2 pin 48
at('C18', 52.0, 25.5, 90)       # VIO_3 pin 64
at('R6', 54.6, 25.8, 270)       # BOOT0 pin 60
at('R7', 57.6, 42.8, 270)       # BOOT1 pin 28

# crystal on pins 5 / 6
at('Y1', 44.0, 32.4, 270)       # pad 1 (OSC_IN) top
at('C10', 44.0, 27.6)
at('C11', 44.0, 37.2)
# reset
at('C12', 47.5, 34.3, 180)
at('R5', 48.6, 25.6, 90)

# VSENSE divider and filter, beside ADC pin 16
at('C27', 47.4, 40.5, 180)
at('R28', 44.0, 40.3)
at('R27', 44.0, 42.4)

# USB-C: receptacle on the right edge, ESD array between it and the MCU
at('J2', W - 3.65, 33.0, 90)
at('U4', 66.3, 32.6)
at('R9', 67.5, 28.6, 180)       # CC2
at('R8', 67.2, 38.4, 180)       # CC1
at('D4', 67.5, 40.4)            # cathode (+5V) left, anode (VBUS) right
at('R10', 72.0, 40.6)
at('C20', 72.0, 42.8)
at('TP5', 67.0, 25.0)
at('TP6', 70.2, 25.0)

# LEDs under MCU pins 25..27
for k, (led, r) in enumerate((('D6', 'R11'), ('D7', 'R12'), ('D8', 'R13'), ('D9', 'R14'))):
    x = 52.0 + 4.6 * k
    at(r, x, 47.6, 270)
    at(led, x, 51.0, 90)        # cathode bottom
