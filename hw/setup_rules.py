#!/usr/bin/env python3
"""Design rules and net classes: writes can.kicad_pro.

JLCPCB 4-layer standard process. Signals 0.2 mm track / 0.15 mm space, vias 0.6 / 0.3 mm.
Highest voltage on the board is the 53 V TVS clamp on VPROT: IPC-2221B B4 (coated) asks 0.1 mm,
so the general 0.15 mm clearance covers it.
"""
import os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'kicad-scripted-pcb', 'tools'))
import project_rules as pr

C = 0.15
pr.write(os.path.join(HERE, 'can.kicad_pro'),
         classes=[pr.netclass('Default', 0.2, 0.6, 0.3, clearance=C),
                  pr.netclass('PLANE', 0.3, 0.6, 0.3, clearance=C),
                  pr.netclass('PWR', 0.5, 0.6, 0.3, clearance=C),
                  pr.netclass('SUPPLY', 0.8, 0.8, 0.4, clearance=C),
                  pr.netclass('USB', 0.2, 0.6, 0.3, clearance=C, dp_width=0.2, dp_gap=0.16)],
         patterns=[('PLANE', 'GND'), ('PLANE', '+3V3'), ('PWR', '+5V'), ('PWR', '*VBUS'), ('SUPPLY', '*OUT?_J'),
                   ('SUPPLY', '*VIN_F'), ('SUPPLY', '*VPROT'), ('SUPPLY', '*/SW'), ('SUPPLY', '*VBUCK'),
                   ('SUPPLY', '*VIN'), ('USB', '*USB*_D?')],
         severities={'lib_footprint_mismatch': 'warning'})
print('rules written: can.kicad_pro')
