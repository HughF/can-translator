#!/usr/bin/env python3
"""Write lib/can.pretty: the J1 header and J2 USB-C footprints.

J2 is KiCad's HRO TYPE-C-31-M-12 footprint with the three silk lines at the receptacle mouth
moved to F.Fab: the mouth sits at the board edge, so they would be clipped.

J1 is the Amphenol ATM13-12PA flanged right-angle header (fits Deutsch DTM plugs), drawn from
the "recommended PCB layout" and the bottom view on sheet 1 of datasheets/ATM13-12PA-BM01.pdf.
Origin: midway between the two mounting holes. Mating face towards -y. Body outlines on F.Fab
are scaled off the drawing and are approximate; the holes are the drawing's dimensions.
"""
import os, re, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'kicad-scripted-pcb', 'tools'))
import kicadlibs

J1 = 'Amphenol_ATM13-12PA_Flange_Horizontal'
PITCH, ROW_NEAR, ROW_FAR, MOUNT = 4.20, 6.35, 12.70, 17.78 / 2
EDGE = -5.0           # board edge, in front of the mounting holes
FLANGE = -10.2        # sealing face of the flange
_n = [0]


def uid():
    _n[0] += 1
    return '(uuid "a7130000-0000-4000-8000-%012x")' % _n[0]


def line(layer, pts, w=0.1, close=False):
    pts = list(pts) + ([pts[0]] if close else [])
    return ''.join('\t(fp_line (start %.3f %.3f) (end %.3f %.3f) (stroke (width %s) (type solid)) (layer "%s") %s)\n'
                   % (x1, y1, x2, y2, w, layer, uid()) for (x1, y1), (x2, y2) in zip(pts, pts[1:]))


def text(kind, name, val, x, y, layer, hide=False):
    return ('\t(property "%s" "%s" (at %s %s 0) (layer "%s") %s%s (effects (font (size 1 1) (thickness 0.15))))\n'
            % (name, val, x, y, layer, '(hide yes) ' if hide else '', uid()))


pins = {}
for n in range(1, 7):                       # far row: pin 1 at +x
    pins[n] = (2.5 * PITCH - PITCH * (n - 1), ROW_FAR)
for n in range(7, 13):                      # near row: pin 7 in front of pin 6
    pins[n] = (-2.5 * PITCH + PITCH * (n - 7), ROW_NEAR)
assert pins[1] == (10.5, 12.7) and abs(pins[6][0] + 10.5) < 1e-9 and abs(pins[12][0] - 10.5) < 1e-9
assert abs(pins[7][0] - pins[6][0]) < 1e-9 and abs(pins[1][0] - pins[6][0] - 21.0) < 1e-9
assert abs((pins[1][0] - pins[6][0]) / 2 - MOUNT - 1.61) < 1e-9          # drawing's 1.61 offset

fp = '(footprint "%s"\n\t(version 20240108)\n\t(generator "gen_fp")\n\t(layer "F.Cu")\n' % J1
fp += '\t(descr "Amphenol ATM13-12PA-BM0x, 12-way sealed right-angle PCB header with flange, fits Deutsch DTM06-12SA")\n'
fp += '\t(tags "ATM DTM sealed automotive 12")\n'
fp += text('ref', 'Reference', 'REF**', 0, 16.6, 'F.SilkS')
fp += text('val', 'Value', J1, 0, 3.2, 'F.Fab')
fp += text('fp', 'Footprint', '', 0, 0, 'F.Fab', True) + text('ds', 'Datasheet', '', 0, 0, 'F.Fab', True)
fp += text('de', 'Description', '', 0, 0, 'F.Fab', True)
fp += '\t(attr through_hole)\n'
body = [(-30.5, FLANGE), (30.5, FLANGE), (30.5, -6.7), (20.5, -6.7), (20.5, 4.5), (14.5, 4.5), (14.5, 15.1),
        (-14.5, 15.1), (-14.5, 4.5), (-20.5, 4.5), (-20.5, -6.7), (-30.5, -6.7)]
fp += line('F.Fab', body, close=True)
fp += line('F.Fab', [(-20.0, FLANGE), (-20.0, -23.1), (20.0, -23.1), (20.0, FLANGE)])        # mating shroud
fp += line('F.Fab', [(-30.5, EDGE), (30.5, EDGE)], 0.05)                                     # board edge
fp += line('F.SilkS', [(-20.6, EDGE + 0.3), (-20.6, 4.6), (-14.6, 4.6), (-14.6, 15.2), (14.6, 15.2), (14.6, 4.6),
                       (20.6, 4.6), (20.6, EDGE + 0.3)], 0.12)
fp += line('F.SilkS', [(12.3, 15.6), (12.9, 16.4), (11.7, 16.4)], 0.12, close=True)          # pin 1 mark
c = 0.25
fp += line('F.CrtYd', [(-30.5 - c, -23.1 - c), (30.5 + c, -23.1 - c), (30.5 + c, -6.7 + c), (20.5 + c, -6.7 + c),
                       (20.5 + c, 4.5 + c), (14.5 + c, 4.5 + c), (14.5 + c, 15.1 + c), (-14.5 - c, 15.1 + c),
                       (-14.5 - c, 4.5 + c), (-20.5 - c, 4.5 + c), (-20.5 - c, -6.7 + c), (-30.5 - c, -6.7 + c)],
           0.05, close=True)
for n, (x, y) in sorted(pins.items()):
    fp += ('\t(pad "%d" thru_hole %s (at %.3f %.3f) (size 2.0 2.0) (drill 1.2) (layers "*.Cu" "*.Mask") '
           '(remove_unused_layers no) %s%s)\n' % (n, 'roundrect' if n == 1 else 'circle', x, y,
                                                    '(roundrect_rratio 0.15) ' if n == 1 else '', uid()))
import math
for x in (-MOUNT, MOUNT):
    fp += '\t(pad "" np_thru_hole circle (at %.3f 0) (size 3.43 3.43) (drill 3.43) (layers "*.Cu" "*.Mask") %s)\n' % (x, uid())
    ring = ' '.join('(xy %.3f %.3f)' % (x + 3.5 * math.cos(math.radians(a)), 3.5 * math.sin(math.radians(a)))
                    for a in range(0, 360, 15))
    # screw head on the bottom side: 4-20 thread-forming screw, keep copper off a 7 mm circle
    fp += ('\t(zone (net 0) (net_name "") (layer "B.Cu") %s (name "J1 screw head") (hatch edge 0.5) '
           '(connect_pads (clearance 0)) (min_thickness 0.25) '
           '(keepout (tracks not_allowed) (vias not_allowed) (pads allowed) (copperpour not_allowed) '
           '(footprints allowed)) (placement (enabled no) (sheetname "")) '
           '(fill (thermal_gap 0.5) (thermal_bridge_width 0.5)) (polygon (pts %s)))\n' % (uid(), ring))
fp += ')\n'
os.makedirs(os.path.join(HERE, 'lib', 'can.pretty'), exist_ok=True)
open(os.path.join(HERE, 'lib', 'can.pretty', J1 + '.kicad_mod'), 'w').write(fp)
usb = 'USB_C_Receptacle_HRO_TYPE-C-31-M-12'
text = open(os.path.join(kicadlibs.footprint_lib('Connector_USB'), usb + '.kicad_mod')).read()
parts = text.split('(fp_line')
moved = 0
for i, p in enumerate(parts[1:], 1):
    head = p.split('(uuid')[0]
    if '"F.SilkS"' in head and re.search(r'\(end -?[\d.]+ 3\.9\)', head):
        parts[i] = p.replace('"F.SilkS"', '"F.Fab"', 1)
        moved += 1
assert moved == 3, moved
text = '(fp_line'.join(parts).replace('"%s"' % usb, '"USB_C_HRO_TYPE-C-31-M-12"')
open(os.path.join(HERE, 'lib', 'can.pretty', 'USB_C_HRO_TYPE-C-31-M-12.kicad_mod'), 'w').write(text)
with open(os.path.join(HERE, 'fp-lib-table'), 'w') as f:
    f.write('(fp_lib_table\n  (version 7)\n  (lib (name "can")(type "KiCad")(uri "${KIPRJMOD}/lib/can.pretty")(options "")(descr ""))\n)\n')
print('lib/can.pretty written')
