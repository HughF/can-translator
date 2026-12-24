#!/usr/bin/env python3
"""Create the unrouted board build/placed.kicad_pcb from the schematic netlist and placement.py.

4 layers: F.Cu signals, B.Cu signals with a GND pour, In1.Cu GND plane, In2.Cu +3V3 plane.

The high-current nets (VIN, OUT1, OUT2), the buck converter and both USB pairs are drawn here before
routing.
"""
import os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'kicad-scripted-pcb', 'tools'))
import boardgen
from placement import P, X0, Y0, W, H


def abs_(pts):
    return [(X0 + x, Y0 + y) for x, y in pts]


def wire(net, layer, width, *pts):
    return (net, layer, width, abs_(pts))


def stitch(net, start, via, width=0.6):
    """a stub from a pad to its own plane via"""
    return wire(net, 'F.Cu', width, start, via), (net, abs_([via])[0], 0.6, 0.3)


GW = 0.3        # ground stub at a receptacle pad

PRE = [
    # input side: J1 pin 1 -> fuse -> series diode -> TVS
    wire('/VIN', 'F.Cu', 1.5, (17.7, 21.5), (17.7, 12.0), (13.362, 7.662), (13.362, 6.0)),
    wire('/power/VIN_F', 'F.Cu', 1.2, (17.638, 6.0), (21.0, 6.0)),
    wire('/VPROT', 'F.Cu', 1.2, (25.0, 6.0), (28.45, 6.0)),
    # VIN to the buck input capacitors, round the top of the buck
    wire('/VPROT', 'F.Cu', 1.0, (28.45, 6.0), (28.45, 2.8), (29.65, 1.6), (54.4, 1.6), (55.2, 2.4), (55.2, 9.4),
         (54.4, 10.2), (53.5, 10.2)),
    wire('/VPROT', 'F.Cu', 0.9, (48.0, 10.2), (51.0, 10.2), (53.5, 10.2)),
    wire('/VPROT', 'F.Cu', 0.6, (48.0, 11.86), (48.0, 10.2)),
    # switch node and bootstrap
    wire('/power/SW', 'F.Cu', 0.6, (47.05, 11.86), (47.05, 12.1), (46.75, 12.4), (44.5, 12.4)),
    wire('/power/SW', 'F.Cu', 1.2, (44.5, 12.4), (41.65, 12.4), (41.25, 12.0)),
    wire('/power/SW', 'F.Cu', 0.5, (43.925, 15.4), (43.925, 12.975), (44.5, 12.4)),
    wire('/power/CB', 'F.Cu', 0.3, (47.05, 14.14), (47.05, 14.7), (46.35, 15.4), (45.48, 15.4)),
    # top-side ground return: C1, C2, C3 -> catch diode anode -> C6, C5 (one bar)
    wire('GND', 'F.Cu', 1.2, (44.5, 8.4), (45.3, 7.6), (46.1, 7.6), (48.0, 7.6), (51.0, 7.6), (53.5, 7.6)),
    wire('GND', 'F.Cu', 0.9, (48.0, 7.6), (48.0, 8.67)),
    wire('GND', 'F.Cu', 0.6, (46.1, 7.6), (46.1, 6.2)),
    wire('GND', 'F.Cu', 1.2, (44.5, 8.4), (44.1, 8.0), (39.0, 8.0), (35.72, 8.0), (34.2, 9.52), (31.7, 9.52),
         (30.0, 9.52)),
    wire('GND', 'F.Cu', 0.6, (30.0, 9.52), (30.0, 8.4)),
    wire('GND', 'F.Cu', 0.5, (48.0, 14.14), (48.0, 15.8)),
    # buck output, EN, FB, and the feedback sense from the output back to R3
    wire('/power/VBUCK', 'F.Cu', 1.2, (36.75, 12.0), (36.27, 12.48), (34.2, 12.48), (33.15, 12.48), (31.7, 12.48)),
    wire('/power/VBUCK', 'F.Cu', 0.8, (33.15, 12.48), (33.15, 15.2)),
    wire('/power/VBUCK', 'F.Cu', 0.2, (36.75, 12.0), (36.75, 16.1), (37.35, 16.7), (47.9, 16.7), (49.3, 18.1), (51.3, 18.1), (52.4, 17.0)),
    wire('/power/EN', 'F.Cu', 0.2, (48.95, 11.86), (48.95, 12.0), (50.78, 12.0), (51.2, 12.42)),
    wire('/power/FB', 'F.Cu', 0.2, (48.95, 14.14), (48.95, 14.5), (49.87, 15.42), (50.6, 15.42), (52.4, 15.42)),
    # TVS ground: a short wide strap to three vias
    wire('GND', 'F.Cu', 1.5, (32.75, 6.0), (32.75, 3.6)),
    wire('GND', 'F.Cu', 0.6, (31.6, 3.6), (33.9, 3.6)),
    # outputs: J1 pin -> FET drain -> flyback diode (the diode track passes between gate and source pads)
    wire('/io/OUT1_J', 'B.Cu', 0.9, (17.7, 38.3), (19.8, 40.4), (19.8, 44.6), (25.2, 50.0)),
    wire('/io/OUT1_J', 'F.Cu', 0.9, (25.2, 50.0), (27.06, 50.0)),
    wire('/io/OUT1_J', 'F.Cu', 0.8, (27.06, 50.0), (31.8, 50.0)),
    wire('/io/OUT2_J', 'F.Cu', 0.9, (11.35, 38.3), (9.2, 40.45), (9.2, 50.0), (13.7, 54.5), (27.06, 54.5)),
    wire('/io/OUT2_J', 'F.Cu', 0.8, (27.06, 54.5), (31.8, 54.5)),
    # MCU ground pins 63, 31, 47 and 18 inwards to their own vias; BOOT0 pull-down ground
    wire('GND', 'F.Cu', 0.25, (52.75, 28.325), (52.75, 29.6)),
    wire('GND', 'F.Cu', 0.25, (59.25, 39.675), (59.25, 38.4)),
    wire('GND', 'F.Cu', 0.6, (54.6, 26.625), (56.0, 26.625)),
    wire('GND', 'F.Cu', 0.25, (61.675, 30.75), (59.9, 30.75)),     # U1 pin 47
    wire('GND', 'F.Cu', 0.25, (52.75, 39.675), (52.75, 38.4)),     # U1 pin 18
    wire('+3V3', 'F.Cu', 0.5, (48.175, 36.3), (48.175, 38.0)),     # C14 - C19
    # USB pair, MCU -> ESD array, 0.2 mm tracks; D- taps straight down to R41
    wire('/USB_DP', 'F.Cu', 0.2, (61.675, 31.75), (64.0, 31.75), (64.1, 31.65), (65.162, 31.65)),
    wire('/USB_DM', 'F.Cu', 0.2, (61.675, 32.25), (63.0, 32.25), (63.5, 32.75), (64.3, 33.55), (65.162, 33.55)),
    wire('/USB_DM', 'F.Cu', 0.2, (63.5, 32.75), (63.5, 35.225)),
    # ESD array -> receptacle; D+ pads A6 / B6 joined on the MCU side, D- pads A7 / B7 behind
    wire('/mcu/USB_C_DP', 'F.Cu', 0.2, (67.438, 31.65), (68.2, 31.65), (68.8, 32.25), (69.25, 32.25), (70.305, 32.25)),
    wire('/mcu/USB_C_DP', 'F.Cu', 0.2, (69.25, 32.25), (69.05, 32.45), (69.05, 33.05), (69.25, 33.25), (70.305, 33.25)),
    wire('/mcu/USB_C_DM', 'F.Cu', 0.2, (67.438, 33.55), (68.75, 33.55), (68.95, 33.75), (70.305, 33.75)),
    wire('/mcu/USB_C_DM', 'F.Cu', 0.2, (70.305, 32.75), (71.4, 32.75), (71.75, 33.1), (71.75, 33.4), (71.4, 33.75),
         (70.305, 33.75)),
    # series resistors -> J1 ESD array, side by side under the MCU
    wire('/io/USB_JR_DM', 'F.Cu', 0.2, (63.5, 36.775), (63.5, 44.5), (63.0, 45.0), (29.45, 45.0), (29.4, 45.05),
         (29.14, 45.05)),
    wire('/io/USB_JR_DP', 'F.Cu', 0.2, (65.2, 36.775), (65.2, 37.2), (63.86, 38.54), (63.86, 44.65), (63.15, 45.36),
         (31.03, 45.36), (29.44, 46.95), (29.14, 46.95)),
    # J1 ESD array -> pins 6 (D+) and 7 (D-)
    wire('/io/USB_J_DP', 'F.Cu', 0.2, (26.86, 46.95), (22.15, 46.95), (17.7, 42.5)),
    wire('/io/USB_J_DM', 'F.Cu', 0.2, (26.86, 45.05), (22.8, 45.05), (18.15, 40.4), (13.45, 40.4), (11.35, 42.5)),
    # U8 ground and +5V to their own vias
    wire('GND', 'F.Cu', 0.4, (66.375, 38.4), (65.0, 38.4)),        # R8 (CC1) ground
    wire('GND', 'F.Cu', 0.4, (29.14, 46.0), (28.0, 46.0)),
    wire('+5V', 'F.Cu', 0.4, (26.86, 46.0), (24.6, 46.0)),
    wire('/VBUS', 'F.Cu', 0.5, (67.438, 32.6), (66.3, 32.6)),
    wire('+3V3', 'F.Cu', 0.25, (48.175, 36.3), (49.0, 36.3), (49.05, 36.25), (50.325, 36.25)),  # C14 - U1 pin 13
    wire('GND', 'F.Cu', 0.4, (52.0, 51.787), (50.5, 51.787)),        # D6 cathode to its own via
    # U5 VIO: capacitor to pin, with its own plane via
    wire('+3V3', 'F.Cu', 0.3, (31.3, 18.775), (32.485, 17.59), (33.52, 17.59)),
    wire('+3V3', 'F.Cu', 0.3, (32.485, 17.59), (32.485, 16.7)),
    # +5V from the USB diode, inwards on B.Cu so it does not loop round under the LEDs
    wire('+5V', 'F.Cu', 0.5, (65.85, 40.4), (64.5, 40.4)),
    wire('+5V', 'B.Cu', 0.5, (64.5, 40.4), (62.5, 42.4), (47.0, 42.4)),
    # receptacle ground pads A12/B1 and A1/B12 to their own vias
    stitch('GND', (70.305, 29.75), (68.9, 29.75), GW)[0],
    stitch('GND', (70.305, 36.25), (69.0, 36.25), GW)[0],
]
VIAS = [('GND', abs_([v])[0], 0.6, 0.3) for v in (
    (68.9, 29.75), (69.0, 36.25), (31.6, 3.6), (32.75, 3.6), (33.9, 3.6), (52.75, 29.6), (59.25, 38.4),
    (56.0, 26.625), (65.0, 38.4), (50.5, 51.787), (59.9, 30.75), (52.75, 38.4), (46.1, 6.2), (39.0, 8.0), (30.0, 9.52), (30.0, 8.4), (48.0, 15.8), (28.0, 46.0))]
VIAS += [('+3V3', abs_([(32.485, 16.7)])[0], 0.6, 0.3), ('/VBUS', abs_([(66.3, 32.6)])[0], 0.6, 0.3), ('+5V', abs_([(64.5, 40.4)])[0], 0.6, 0.3),
         ('+5V', abs_([(24.6, 46.0)])[0], 0.6, 0.3),
         ('/io/OUT1_J', abs_([(25.2, 50.0)])[0], 1.0, 0.5)]

out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, 'build', 'placed.kicad_pcb')
boardgen.build(netlist=os.path.join(HERE, 'build', 'can.net'),
               template=os.path.join(HERE, 'board_template.kicad_pcb'),
               out=out, placement=P, footprint_dirs={'can': os.path.join(HERE, 'lib', 'can.pretty')}, outline=(X0, Y0, W, H),
               planes=[('In1.Cu', 'GND', {'thermal_spoke': 0.5}),
                       ('In2.Cu', '+3V3', {'thermal_spoke': 0.5}),
                       ('B.Cu', 'GND', {'thermal_spoke': 0.5})],
               prewire=PRE, previas=VIAS)

# lock the hand-drawn copper: the router never rips up, prunes or re-bends a locked track
# (finish.py unlocks it again)
import pcbnew
b = pcbnew.LoadBoard(out)
for t in list(b.GetTracks()):
    t.SetLocked(True)
pcbnew.SaveBoard(out, b, True)

# pcbnew gives every item a random UUID and saves in UUID order, so two builds differ and the router
# then routes them differently. Derive each UUID from the text of its item instead, and save again.
import hashlib, re, uuid
UUID = re.compile(r'\(uuid "[0-9a-f-]+"\)')
text = open(out).read()
blocks = re.split(r'(?m)^(?=\t\()', text)        # one block per top-level item
for i, blk in enumerate(blocks):
    key = UUID.sub('', blk)
    count = iter(range(10000))
    blocks[i] = UUID.sub(lambda m: '(uuid "%s")' % uuid.uuid5(uuid.NAMESPACE_URL, '%s#%d' % (key, next(count))), blk)
open(out, 'w').write(''.join(blocks))
pcbnew.SaveBoard(out, pcbnew.LoadBoard(out), True)
# tracks and vias of one net still come out in a varying order: sort each run of them
text = open(out).read()
blocks = re.split(r'(?m)^(?=\t\()', text)
i = 0
while i < len(blocks):
    j = i
    while j < len(blocks) and blocks[j].startswith(('\t(segment', '\t(via')) and blocks[j].endswith('\t)\n'):
        j += 1
    blocks[i:j] = sorted(blocks[i:j])
    i = j + 1
open(out, 'w').write(''.join(blocks))
