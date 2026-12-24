#!/usr/bin/env python3
"""Silkscreen finishing: finish.py routed.kicad_pcb out.kicad_pcb

Writes the pin names, switch positions, button, LED, test-pad and board names at fixed places,
then moves every part reference to a free spot with the same search tools/silk_refs.py uses
(references with no room, or under one of the fixed names, are hidden).
"""
import os, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.join(HERE, '..', '..', 'kicad-scripted-pcb', 'tools')
sys.path.insert(0, HERE)
import pcbnew
from placement import P, X0, Y0

mm, tomm = pcbnew.FromMM, pcbnew.ToMM
routed, out = sys.argv[1], sys.argv[2]
subprocess.run([sys.executable, os.path.join(TOOLS, 'silk_refs.py'), routed, out], check=True)
b = pcbnew.LoadBoard(out)
texts = []


def text(s, x, y, size=0.9, angle=0, left=False):
    t = pcbnew.PCB_TEXT(b)
    t.SetText(s)
    t.SetLayer(pcbnew.F_SilkS)
    t.SetTextSize(pcbnew.VECTOR2I(mm(size), mm(size)))
    t.SetTextThickness(mm(0.15 if size < 1.2 else 0.22))
    if left:
        t.SetHorizJustify(pcbnew.GR_TEXT_H_ALIGN_LEFT)
    t.SetTextAngle(pcbnew.EDA_ANGLE(angle, pcbnew.DEGREES_T))
    t.SetPosition(pcbnew.VECTOR2I(mm(X0 + x), mm(Y0 + y)))
    b.Add(t)
    texts.append(t)


rel = lambda ref: (P[ref][0] - X0, P[ref][1] - Y0)
# J1 pin names and numbers, one two-line label per column, just behind the connector body
jx, jy = rel('J1')
for k, pair in enumerate((('1 VIN', '12 GND'), ('2 A_H', '11 A_L'), ('3 B_H', '10 B_L'), ('4 IN1', '9 IN2'),
                          ('5 OUT1', '8 OUT2'), ('6 D+', '7 D-'))):
    y = jy - 10.5 + 4.2 * k
    text(pair[0], jx + 15.7, y - 0.65, 0.8, left=True)
    text(pair[1], jx + 15.7, y + 0.65, 0.8, left=True)
# switch positions, beside each pole's termination resistor
for ref, name, dy in (('R17', 'TERM A', -1.6), ('R18', 'TERM B', 1.6)):
    x, y = rel(ref)
    text(name, x, y + dy, 0.8)
for ref, name, dx in (('SW3', 'RESET', -2.0), ('SW2', 'BOOT', 1.5)):
    x, y = rel(ref)
    text(name, x + dx, y + 3.6, 1.0)
for ref, name in (('D6', 'PWR'), ('D7', 'STAT'), ('D8', 'A'), ('D9', 'B')):
    x, y = rel(ref)
    text(name, x, y + 2.3, 0.9)
for ref, name, dy in (('TP1', 'VPROT', 1.85), ('TP2', '+5V', -1.85), ('TP3', '3V3', -1.85), ('TP4', 'GND', -1.85),
                      ('TP5', 'TX', 1.85), ('TP6', 'RX', 1.85)):
    x, y = rel(ref)
    text(name, x, y + dy, 0.8)
x, y = rel('J3')
for i, name in enumerate(['3V3', 'DIO', 'CLK', 'GND', 'RST']):
    text(name, x + 2.54 * i, y - 2.9, 0.8, 90)
text('CAN TRANSLATOR', 58.0, 57.0, 1.5)
text('rev A', 58.0, 59.4, 1.2)


def box(o):
    bb = o.GetBoundingBox()
    return (tomm(bb.GetLeft()), tomm(bb.GetTop()), tomm(bb.GetRight()), tomm(bb.GetBottom()))


def hit(p, q, gap=0.1):
    return not (p[2] + gap <= q[0] or q[2] + gap <= p[0] or p[3] + gap <= q[1] or q[3] + gap <= p[1])


hidden = []
boxes = [box(t) for t in texts]
for f in b.GetFootprints():
    r = f.Reference()
    if r.IsVisible() and (f.GetReference().startswith(('TP', 'H')) or any(hit(box(r), q) for q in boxes)):
        r.SetVisible(False)
        hidden.append(f.GetReference())
for t in list(b.GetTracks()):
    t.SetLocked(False)      # build_pcb.py locked the hand-drawn copper for the router
pcbnew.ZONE_FILLER(b).Fill(b.Zones())
pcbnew.SaveBoard(out, b, True)
print('fixed silk texts: %d; references hidden under them: %s' % (len(texts), ' '.join(sorted(hidden)) or 'none'))
