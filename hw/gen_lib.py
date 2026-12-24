#!/usr/bin/env python3
"""Write lib/can.kicad_sym: the CH32V307RCT6 (LQFP64M) symbol.

Pin numbers from CH32V303_305_307_317 datasheet V3.9: the LQFP64M package drawing in section 3.1.1
(PDF page 25), cross-checked with the LQFP64M column of Table 3-1.
"""
import os
HERE = os.path.dirname(os.path.abspath(__file__))

PINS = """1 VBAT|2 PC13|3 PC14|4 PC15|5 OSC_IN|6 OSC_OUT|7 NRST|8 PC0|9 PC1|10 PC2|11 PC3|12 VSSA|13 VDDA|
14 PA0|15 PA1|16 PA2|17 PA3|18 VSS_4|19 VDD_4|20 PA4|21 PA5|22 PA6|23 PA7|24 PC4|25 PC5|26 PB0|27 PB1|
28 PB2/BOOT1|29 PB10|30 PB11|31 VSS_1|32 VIO_1|33 PB12|34 PB13|35 PB14|36 PB15|37 PC6|38 PC7|39 PC8|
40 PC9|41 PA8|42 PA9|43 PA10|44 PA11|45 PA12|46 PA13|47 VSS_2|48 VDD_2|49 PA14|50 PA15|51 PC10|52 PC11|
53 PC12|54 PD2|55 PB3|56 PB4|57 PB5|58 PB6|59 PB7|60 BOOT0|61 PB8|62 PB9|63 VSS_3|64 VIO_3"""
PINS = {int(a): b for a, b in (p.strip().split(' ', 1) for p in PINS.replace('\n', '').split('|'))}
assert sorted(PINS) == list(range(1, 65)) and len(set(PINS.values())) == 64


def ptype(name):
    if name.startswith(('VSS', 'VDD', 'VIO', 'VBAT')):
        return 'power_in'
    return 'input' if name == 'BOOT0' else 'bidirectional'


def pin(num, x, y, angle):
    return ('(pin %s line (at %g %g %d) (length 2.54) (name "%s" (effects (font (size 1.27 1.27)))) '
            '(number "%d" (effects (font (size 1.27 1.27)))))' % (ptype(PINS[num]), x, y, angle, PINS[num], num))


# drawn by function (not as the package): supplies on top, grounds below, ports at the sides
BY_NAME = {v.split('/')[0]: k for k, v in PINS.items()}
LEFT = ['OSC_IN', 'OSC_OUT', 'NRST', 'BOOT0', None] + ['PA%d' % i for i in range(16)] + [None] + ['PC%d' % i for i in range(8)]
RIGHT = ['PB%d' % i for i in range(16)] + [None] + ['PC%d' % i for i in range(8, 16)] + [None, 'PD2']
TOP = ['VBAT', 'VDDA', 'VDD_2', 'VDD_4', 'VIO_1', 'VIO_3']
BOTTOM = ['VSSA', 'VSS_1', 'VSS_2', 'VSS_3', 'VSS_4']
pins = []
for i, n in enumerate(LEFT):
    if n:
        pins.append(pin(BY_NAME[n], -22.86, 30.48 - 2.54 * i, 0))
for i, n in enumerate(RIGHT):
    if n:
        pins.append(pin(BY_NAME[n], 22.86, 30.48 - 2.54 * i, 180))
for i, n in enumerate(TOP):
    pins.append(pin(BY_NAME[n], -19.05 + 7.62 * i, 48.26, 270))
for i, n in enumerate(BOTTOM):
    pins.append(pin(BY_NAME[n], -15.24 + 7.62 * i, -48.26, 90))
assert len(pins) == 64
prop = lambda k, v, y, hide=False: ('(property "%s" "%s" (at 0 %g 0) %s(effects (font (size 1.27 1.27))))'
                                    % (k, v, y, '(hide yes) ' if hide else ''))
with open(os.path.join(HERE, 'lib', 'can.kicad_sym'), 'w') as f:
    f.write('(kicad_symbol_lib (version 20251024) (generator "gen_lib") (generator_version "10.0")\n'
            '(symbol "CH32V307RCT6" (exclude_from_sim no) (in_bom yes) (on_board yes)\n' +
            prop('Reference', 'U', 1.27) + prop('Value', 'CH32V307RCT6', -1.27) +
            prop('Footprint', 'Package_QFP:LQFP-64_10x10mm_P0.5mm', 0, True) + prop('Datasheet', '', 0, True) +
            prop('Description', 'WCH RISC-V MCU, 2x CAN, USB, LQFP64M', 0, True) +
            '\n(symbol "CH32V307RCT6_0_1" (rectangle (start -20.32 45.72) (end 20.32 -45.72) '
            '(stroke (width 0.254) (type default)) (fill (type background))))\n'
            '(symbol "CH32V307RCT6_1_1"\n' + '\n'.join(pins) + ')))\n')
with open(os.path.join(HERE, 'sym-lib-table'), 'w') as f:
    f.write('(sym_lib_table\n  (version 7)\n  (lib (name "can")(type "KiCad")(uri "${KIPRJMOD}/lib/can.kicad_sym")(options "")(descr ""))\n)\n')
print('lib/can.kicad_sym written')
