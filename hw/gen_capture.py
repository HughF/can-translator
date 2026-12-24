#!/usr/bin/env python3
"""Generate the CAN translator rev A schematic. THIS FILE IS THE NETLIST.

  ** It OVERWRITES can.kicad_sch and its sheets. Do not run it again once
  ** the schematic has been edited by hand in the schematic editor.

Sheets
  power  supply chain: fuse, reverse diode, TVS, buck to 5.27 V, OR-ing diodes, 3.3 V LDO
  mcu    CH32V307RCT6, clock, reset, boot, USB-C, LEDs, debug header, test pads
  can    two TJA1051T/3 channels with bus TVS and switched termination
  io     J1 sealed header, two inputs, two low-side outputs, supply sense

Component choices and calculations are in README.md.
"""
import json, os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.join(HERE, '..', '..', 'kicad-scripted-pcb', 'tools')
sys.path.insert(0, TOOLS)
import symlib
from schgen import Schematic, Part, snap

symlib.register('can', os.path.join(HERE, 'lib', 'can.kicad_sym'))

S = Schematic('can', [('power', 'can_power.kicad_sch', 'Supply: protection, 5.27 V buck, 3.3 V LDO'),
                      ('mcu', 'can_mcu.kicad_sch', 'CH32V307, clock, USB, LEDs, debug'),
                      ('can', 'can_can.kicad_sch', 'CAN bus A and bus B'),
                      ('io', 'can_io.kicad_sch', 'Main connector, inputs, outputs, USB on J1')],
              rev='A', company='CAN translator', flag_y={'power': 259.08, 'mcu': 271.78, 'can': 259.08, 'io': 259.08})

R0603 = 'Resistor_SMD:R_0603_1608Metric'
R1206 = 'Resistor_SMD:R_1206_3216Metric'
C0603 = 'Capacitor_SMD:C_0603_1608Metric'
C1206 = 'Capacitor_SMD:C_1206_3216Metric'
TPFP = 'TestPoint:TestPoint_Pad_D1.5mm'

# value -> (LCSC, MPN, manufacturer)
RES = {'22': ('C23345', '0603WAF220JT5E'), '220': ('C22962', '0603WAF2200T5E'), '100': ('C22775', '0603WAF1000T5E'), '1k': ('C21190', '0603WAF1001T5E'), '5.1k': ('C23186', '0603WAF5101T5E'),
       '10k': ('C25804', '0603WAF1002T5E'), '22k': ('C31850', '0603WAF2202T5E'), '33k': ('C4216', '0603WAF3302T5E'),
       '30k': ('C22984', '0603WAF3002T5E'), '100k': ('C25803', '0603WAF1003T5E'), '1M': ('C22935', '0603WAF1004T5E')}
CAP = {'33p': ('C1663', 'CL10C330JB8NNNC', 'Samsung', C0603), '4.7n': ('C53987', '0603B472K500NT', 'FH', C0603),
       '100n': ('C14663', 'CC0603KRX7R9BB104', 'Yageo', C0603), '100n 100V': ('C15725', 'CL10B104KC8NNNC', 'Samsung', C0603),
       '470n': ('C1623', 'CL10B474KA8NNNC', 'Samsung', C0603), '1u': ('C15849', 'CL10A105KB8NNNC', 'Samsung', C0603),
       '4.7u': ('C19666', 'CL10A475KO8NNNC', 'Samsung', C0603), '2.2u 100V': ('C170101', 'CL31B225KCHSNNE', 'Samsung', C1206),
       '22u 25V': ('C12891', 'CL31A226KAHNNNE', 'Samsung', C1206)}


def F(lcsc, mpn, mfr, desc=''):
    return {'LCSC': lcsc, 'MPN': mpn, 'Manufacturer': mfr, 'Description': desc}


def put(sheet, x, y, ref, lib, value, fp, nets, rot=0, **kw):
    return S.add(sheet, Part(ref, lib, value, fp, nets, at=(snap(x), snap(y)), rot=rot, **kw))


def R(sheet, x, y, ref, val, a, b, desc='', rot=0, fp=R0603):
    lc = RES.get(val)
    assert lc or val == '120', 'no part number for resistor %s' % val
    f = F(lc[0], lc[1], 'UNI-ROYAL', desc) if lc else F('C17909', '1206W4F1200T5E', 'UNI-ROYAL', desc)
    return put(sheet, x, y, ref, 'Device:R', val, fp, {1: a, 2: b}, rot=rot, fields=f)


def C(sheet, x, y, ref, val, a, b, desc=''):
    lcsc, mpn, mfr, fp = CAP[val]
    return put(sheet, x, y, ref, 'Device:C', val, fp, {1: a, 2: b}, fields=F(lcsc, mpn, mfr, desc))


def SCH(sheet, x, y, ref, k, a, desc, lib='Device:D_Schottky', rot=0):
    """Schottky: k = cathode net (pin 1), a = anode net"""
    parts = {'SS210': ('SS210', 'Diode_SMD:D_SMA', F('C14996', 'SS210', 'MDD', desc)),
             'B5819W': ('B5819W', 'Diode_SMD:D_SOD-123', F('C8598', 'B5819W SL', 'CJ', desc))}
    name = 'B5819W' if ref in ('D3', 'D4') else 'SS210'
    val, fp, f = parts[name]
    return put(sheet, x, y, ref, lib, val, fp, {1: k, 2: a}, rot=rot, fields=f)


def TP(sheet, x, y, ref, net, name):
    return put(sheet, x, y, ref, 'Connector:TestPoint', name, TPFP, {1: net}, bom=False)


# =========================================================== power
SH = 'power'
put(SH, 45.72, 55.88, 'F1', 'Device:Polyfuse', '500mA 60V', 'Fuse:Fuse_1812_4532Metric', {1: 'VIN', 2: 'VIN_F'}, rot=90,
    fields=F('C70113', 'mSMD050-60V', 'TECHFUSE', 'resettable fuse, 0.5 A hold'))
SCH(SH, 86.36, 55.88, 'D1', 'VPROT', 'VIN_F', 'reverse-polarity series diode, 100 V 2 A', rot=180)
put(SH, 121.92, 55.88, 'D2', 'Device:D_TVS', 'SMBJ33A', 'Diode_SMD:D_SMB', {1: 'VPROT', 2: 'GND'}, rot=0,
    fields=F('C224019', 'SMBJ33A', 'Littelfuse', 'TVS 33 V stand-off, 600 W'))
C(SH, 154.94, 73.66, 'C1', '2.2u 100V', 'VPROT', 'GND', 'buck input')
C(SH, 172.72, 73.66, 'C2', '2.2u 100V', 'VPROT', 'GND', 'buck input')
C(SH, 190.5, 73.66, 'C3', '100n 100V', 'VPROT', 'GND', 'buck input, HF, at U2 VIN')
R(SH, 213.36, 66.04, 'R1', '100k', 'VPROT', 'EN', 'undervoltage lockout, top')
R(SH, 213.36, 91.44, 'R2', '33k', 'EN', 'GND', 'undervoltage lockout, bottom: on at about 4.9 V VPROT')
put(SH, 256.54, 68.58, 'U2', 'Regulator_Switching:LMR16006YQ', 'LMR16006XDDCR', 'Package_TO_SOT_SMD:TSOT-23-6',
    {1: 'CB', 2: 'GND', 3: 'FB', 4: 'EN', 5: 'VPROT', 6: 'SW'},
    fields=F('C87080', 'LMR16006XDDCR', 'Texas Instruments', '60 V 0.6 A buck, 700 kHz'))
C(SH, 294.64, 50.8, 'C4', '470n', 'CB', 'SW', 'bootstrap')
SCH(SH, 307.34, 83.82, 'D5', 'SW', 'GND', 'buck catch diode, 100 V 2 A', rot=0)
put(SH, 332.74, 66.04, 'L1', 'Device:L', '33uH', 'Inductor_SMD:L_Sunlord_SWPA6045S', {1: 'SW', 2: 'VBUCK'}, rot=90,
    fields=F('C83451', 'SWPA6045S330MT', 'Sunlord', 'Isat 1.65 A, DCR 178 mOhm max'))
C(SH, 355.6, 73.66, 'C5', '22u 25V', 'VBUCK', 'GND', 'buck output')
C(SH, 373.38, 73.66, 'C6', '22u 25V', 'VBUCK', 'GND', 'buck output')
R(SH, 394.97, 66.04, 'R3', '30k', 'VBUCK', 'FB', 'FB divider, top: Vout = 0.765 (1 + 30/5.1) = 5.27 V')
R(SH, 394.97, 91.44, 'R4', '5.1k', 'FB', 'GND', 'FB divider, bottom')
SCH(SH, 63.5, 134.62, 'D3', '+5V', 'VBUCK', 'buck output into +5V rail', rot=180)
SCH(SH, 63.5, 157.48, 'D4', '+5V', 'VBUS', 'USB VBUS into +5V rail', rot=180)
C(SH, 96.52, 160.02, 'C7', '4.7u', '+5V', 'GND', 'LDO input')
put(SH, 139.7, 142.24, 'U3', 'Regulator_Linear:AP2112K-3.3', 'AP2112K-3.3', 'Package_TO_SOT_SMD:SOT-23-5',
    {1: '+5V', 2: 'GND', 3: '+5V', 4: None, 5: '+3V3'},
    fields=F('C51118', 'AP2112K-3.3TRG1', 'Diodes Incorporated', '3.3 V 600 mA LDO'))
C(SH, 180.34, 160.02, 'C8', '4.7u', '+3V3', 'GND', 'LDO output')
C(SH, 198.12, 160.02, 'C9', '4.7u', '+5V', 'GND', 'bulk for the CAN transceivers')
TP(SH, 228.6, 160.02, 'TP1', 'VPROT', 'VPROT')
TP(SH, 248.92, 160.02, 'TP2', '+5V', '+5V')
TP(SH, 269.24, 160.02, 'TP3', '+3V3', '+3V3')
TP(SH, 289.56, 160.02, 'TP4', 'GND', 'GND')
for i in range(4):
    put(SH, 50.8 + i * 25.4, 220.98, 'H%d' % (i + 1), 'Mechanical:MountingHole', 'M3',
        'MountingHole:MountingHole_3.2mm_M3', {}, bom=False)
for i in range(3):
    put(SH, 165.1 + i * 25.4, 220.98, 'FID%d' % (i + 1), 'Mechanical:Fiducial', 'Fiducial',
        'Fiducial:Fiducial_1mm_Mask2mm', {}, bom=False)
S.note(SH, 25.4, 25.4, 'Supply. VIN 6 to 36 V from J1. U2 makes VBUCK = 5.27 V; D3 / D4 OR it with USB VBUS into +5V.',
       size=1.778)

# =========================================================== mcu
SH = 'mcu'
MCU = {1: '+3V3', 5: 'OSC_IN', 6: 'OSC_OUT', 7: 'NRST', 12: 'GND', 13: '+3V3', 14: 'IN1', 15: 'IN2', 16: 'VSENSE',
       17: 'OUT1', 18: 'GND', 19: '+3V3', 20: 'OUT2', 21: 'CANB_S', 25: 'LED_STATUS', 26: 'LED_A', 27: 'LED_B',
       28: 'BOOT1', 31: 'GND', 32: '+3V3', 33: 'CANB_RX', 34: 'CANB_TX', 42: 'UART_TX', 43: 'UART_RX',
       44: 'USB_DM', 45: 'USB_DP', 46: 'SWDIO', 47: 'GND', 48: '+3V3', 49: 'SWCLK', 57: 'CANA_S', 60: 'BOOT0',
       61: 'CANA_RX', 62: 'CANA_TX', 63: 'GND', 64: '+3V3'}
put(SH, 152.4, 101.6, 'U1', 'can:CH32V307RCT6', 'CH32V307RCT6', None, MCU, rest='NC',
    fields=F('C2988083', 'CH32V307RCT6', 'WCH', 'RISC-V MCU, 2x CAN, USB, LQFP64M'))
# crystal
put(SH, 45.72, 60.96, 'Y1', 'Device:Crystal', '8MHz', 'Crystal:Crystal_SMD_5032-2Pin_5.0x3.2mm',
    {1: 'OSC_IN', 2: 'OSC_OUT'}, fields=F('C115962', 'X50328MSB2GI', 'YXC', '8 MHz, CL 20 pF, ESR 80 Ohm max'))
C(SH, 33.02, 81.28, 'C10', '33p', 'OSC_IN', 'GND', 'crystal load')
C(SH, 58.42, 81.28, 'C11', '33p', 'OSC_OUT', 'GND', 'crystal load')
# reset and boot
R(SH, 40.64, 116.84, 'R5', '10k', '+3V3', 'NRST', 'NRST pull-up')
C(SH, 58.42, 124.46, 'C12', '100n', 'NRST', 'GND', 'NRST filter')
put(SH, 40.64, 144.78, 'SW3', 'Switch:SW_Push', 'RESET', 'Button_Switch_SMD:SW_Push_1P1T_XKB_TS-1187A',
    {1: 'NRST', 2: 'GND'}, fields=F('C318884', 'TS-1187A-B-A-B', 'XKB', 'reset button'))
put(SH, 40.64, 172.72, 'SW2', 'Switch:SW_Push', 'BOOT', 'Button_Switch_SMD:SW_Push_1P1T_XKB_TS-1187A',
    {1: '+3V3', 2: 'BOOT0'}, fields=F('C318884', 'TS-1187A-B-A-B', 'XKB', 'BOOT0 button'))
R(SH, 40.64, 195.58, 'R6', '10k', 'BOOT0', 'GND', 'BOOT0 pull-down')
R(SH, 66.04, 195.58, 'R7', '10k', 'BOOT1', 'GND', 'BOOT1 / PB2 pull-down')
# decoupling: C13..C18 on VBAT, VDDA, VDD_4, VIO_1, VDD_2, VIO_3
for k, (ref, what) in enumerate([('C13', 'VBAT pin 1'), ('C14', 'VDDA pin 13'), ('C15', 'VDD_4 pin 19'),
                                 ('C16', 'VIO_1 pin 32'), ('C17', 'VDD_2 pin 48'), ('C18', 'VIO_3 pin 64')]):
    C(SH, 101.6 + 15.24 * k, 218.44, ref, '100n', '+3V3', 'GND', 'decoupling, ' + what)
C(SH, 193.04, 218.44, 'C19', '1u', '+3V3', 'GND', 'VDDA pin 13, extra')
# USB
put(SH, 363.22, 76.2, 'J2', 'Connector:USB_C_Receptacle_USB2.0_16P', 'USB-C',
    'can:USB_C_HRO_TYPE-C-31-M-12',
    {'A1': 'GND', 'A12': 'GND', 'B1': 'GND', 'B12': 'GND', 'A4': 'VBUS', 'A9': 'VBUS', 'B4': 'VBUS', 'B9': 'VBUS',
     'A5': 'CC1', 'B5': 'CC2', 'A6': 'USB_C_DP', 'B6': 'USB_C_DP', 'A7': 'USB_C_DM', 'B7': 'USB_C_DM',
     'A8': None, 'B8': None, 'S1': 'SHIELD'}, fields=F('C165948', 'TYPE-C-31-M-12', 'Korean Hroparts', 'USB-C 2.0 receptacle'))
put(SH, 279.4, 76.2, 'U4', 'Power_Protection:USBLC6-2SC6', 'USBLC6-2SC6', 'Package_TO_SOT_SMD:SOT-23-6',
    {1: 'USB_DP', 6: 'USB_C_DP', 3: 'USB_DM', 4: 'USB_C_DM', 2: 'GND', 5: 'VBUS'},
    fields=F('C7519', 'USBLC6-2SC6', 'STMicroelectronics', 'USB ESD array'))
R(SH, 335.28, 124.46, 'R8', '5.1k', 'CC1', 'GND', 'CC1')
R(SH, 353.06, 124.46, 'R9', '5.1k', 'CC2', 'GND', 'CC2')
R(SH, 375.92, 124.46, 'R10', '1M', 'SHIELD', 'GND', 'shield bleed')
C(SH, 396.24, 124.46, 'C20', '4.7n', 'SHIELD', 'GND', 'shield HF to ground')
# LEDs: MCU drives the cathode side low
for k, (ref, rref, name, net, val, lcsc, mpn) in enumerate([
        ('D6', 'R11', 'PWR', None, 'white', 'C2290', 'KT-0603W'),
        ('D7', 'R12', 'STATUS', 'LED_STATUS', 'red', 'C2286', 'KT-0603R'),
        ('D8', 'R13', 'A', 'LED_A', 'white', 'C2290', 'KT-0603W'),
        ('D9', 'R14', 'B', 'LED_B', 'white', 'C2290', 'KT-0603W')]):
    x = 254.0 + 45.72 * k
    cath = net or 'GND'
    # white needs about 2.8 V: 220 ohm gives it 1 to 3 mA from 3.3 V; red gets 1.4 mA through 1 k
    R(SH, x, 162.56, rref, '220' if val == 'white' else '1k', '+3V3', 'LEDA_' + name, 'LED ' + name)
    put(SH, x, 205.74, ref, 'Device:LED', name, 'LED_SMD:LED_0603_1608Metric', {1: cath, 2: 'LEDA_' + name}, rot=0,
        fields=F(lcsc, mpn, 'KENTO', val + ' LED, ' + name))
put(SH, 279.4, 228.6, 'J3', 'Connector_Generic:Conn_01x05', 'SWD', 'Connector_PinHeader_2.54mm:PinHeader_1x05_P2.54mm_Vertical',
    {1: '+3V3', 2: 'SWDIO', 3: 'SWCLK', 4: 'GND', 5: 'NRST'},
    fields=F('C492404', 'PZ254V-11-05P', 'XFCN', 'debug header, through hole'))
TP(SH, 320.04, 228.6, 'TP5', 'UART_TX', 'TX')
TP(SH, 345.44, 228.6, 'TP6', 'UART_RX', 'RX')
S.note(SH, 25.4, 25.4, 'MCU. VIO, VDD and VDDA all on +3V3; 100 nF per supply pin (datasheet figure 4-1-1).', size=1.778)

# =========================================================== can
SH = 'can'
for n, (ch, y) in enumerate((('A', 71.12), ('B', 172.72))):
    u, tvs, rs, rt = ('U5', 'D10', 'R15', 'R17') if ch == 'A' else ('U6', 'D11', 'R16', 'R18')
    c1, c2 = ('C21', 'C22') if ch == 'A' else ('C23', 'C24')
    hn, ln = 'CAN%s_H' % ch, 'CAN%s_L' % ch
    R(SH, 50.8, y - 15.24, rs, '10k', '+3V3', 'CAN%s_S' % ch, 'S pull-up: listen-only until firmware drives low')
    put(SH, 127.0, y, u, 'Interface_CAN_LIN:TJA1051T-3', 'TJA1051T/3', None,
        {1: 'CAN%s_TX' % ch, 2: 'GND', 3: '+5V', 4: 'CAN%s_RX' % ch, 5: '+3V3', 6: ln, 7: hn, 8: 'CAN%s_S' % ch},
        fields=F('C38695', 'TJA1051T/3/1J', 'NXP', 'CAN transceiver, VIO 3.3 V, silent input'))
    C(SH, 172.72, y - 15.24, c1, '100n', '+5V', 'GND', 'VCC decoupling')
    C(SH, 190.5, y - 15.24, c2, '100n', '+3V3', 'GND', 'VIO decoupling')
    put(SH, 223.52, y, tvs, 'Power_Protection:NUP2105L', 'NUP2105L', 'Package_TO_SOT_SMD:SOT-23',
        {1: hn, 2: ln, 3: 'GND'}, fields=F('C14486', 'NUP2105LT1G', 'onsemi', 'dual CAN TVS, 24 V stand-off'))
    R(SH, 269.24, y, rt, '120', hn, 'TERM%s' % ch, 'termination, switched by SW1', fp=R1206)
put(SH, 330.2, 121.92, 'SW1', 'Switch:SW_DIP_x02', 'TERM A / TERM B',
    'Button_Switch_SMD:SW_DIP_SPSTx02_Slide_6.7x6.64mm_W8.61mm_P2.54mm_LowProfile',
    {1: 'TERMA', 4: 'CANA_L', 2: 'TERMB', 3: 'CANB_L'}, fields=F('C54949', 'DSIC02LSGET', 'KINGTEK', '2-pole DIP switch'))

# =========================================================== io
SH = 'io'
put(SH, 38.1, 116.84, 'J1', 'Connector_Generic:Conn_01x12', 'J1',
    'can:Amphenol_ATM13-12PA_Flange_Horizontal',
    {1: 'VIN', 12: 'GND', 2: 'CANA_H', 11: 'CANA_L', 3: 'CANB_H', 10: 'CANB_L', 4: 'IN1_J', 9: 'IN2_J',
     5: 'OUT1_J', 8: 'OUT2_J', 6: 'USB_J_DP', 7: 'USB_J_DM'}, rot=180,
    fields=F('', 'ATM13-12PA-BM03', 'Amphenol Sine', '12-way sealed right-angle header, flanged, fits Deutsch DTM06-12SA'))
# USB on J1 pins 6 / 7, so the module can be programmed with the enclosure closed.
# Removing R40 / R41 disconnects it.
put(SH, 96.52, 190.5, 'U8', 'Power_Protection:USBLC6-2SC6', 'USBLC6-2SC6', 'Package_TO_SOT_SMD:SOT-23-6',
    {1: 'USB_JR_DP', 6: 'USB_J_DP', 3: 'USB_JR_DM', 4: 'USB_J_DM', 2: 'GND', 5: '+5V'},
    fields=F('C7519', 'USBLC6-2SC6', 'STMicroelectronics', 'ESD array for USB on J1'))
R(SH, 137.16, 185.42, 'R40', '22', 'USB_JR_DP', 'USB_DP', 'J1 USB D+ series, remove to disconnect', rot=90)
R(SH, 137.16, 195.58, 'R41', '22', 'USB_JR_DM', 'USB_DM', 'J1 USB D- series, remove to disconnect', rot=90)
for i, (ch, y) in enumerate((('1', 58.42), ('2', 111.76))):
    rs, rd, c, d = (('R19', 'R20', 'C25', 'D12') if ch == '1' else ('R21', 'R22', 'C26', 'D13'))
    jn, n = 'IN%s_J' % ch, 'IN' + ch
    R(SH, 114.3, y - 10.16, rs, '100k', jn, n, 'input series resistor', rot=90)
    R(SH, 137.16, y + 5.08, rd, '22k', n, 'GND', 'input divider')
    C(SH, 157.48, y + 5.08, c, '100n', n, 'GND', 'input filter')
    put(SH, 193.04, y, d, 'Diode:BAV99', 'BAV99', 'Package_TO_SOT_SMD:SOT-23', {1: 'GND', 2: '+3V3', 3: n},
        fields=F('C2500', 'BAV99,215', 'Nexperia', 'clamp to GND and +3V3'))
for i, (ch, y) in enumerate((('1', 165.1), ('2', 215.9))):
    q, rg, rpd, d = (('Q1', 'R23', 'R24', 'D14') if ch == '1' else ('Q2', 'R25', 'R26', 'D15'))
    jn, n, g = 'OUT%s_J' % ch, 'OUT' + ch, 'OUT%s_G' % ch
    R(SH, 114.3, y, rg, '100', n, g, 'gate resistor', rot=90)
    R(SH, 137.16, y + 12.7, rpd, '100k', g, 'GND', 'gate pull-down: output off at reset')
    put(SH, 177.8, y, q, 'Transistor_FET:2N7002', 'SSM3K2615R', 'Package_TO_SOT_SMD:SOT-23', {1: g, 2: 'GND', 3: jn},
        fields=F('C22371361', 'SSM3K2615R,LXGF', 'Toshiba', '60 V 2 A, Rds specified at 3.3 V, AEC-Q101'))
    SCH(SH, 218.44, y - 10.16, d, 'VPROT', jn, 'flyback diode to VPROT', rot=0)
R(SH, 299.72, 58.42, 'R27', '100k', 'VPROT', 'VSENSE', 'supply sense, top')
R(SH, 299.72, 93.98, 'R28', '10k', 'VSENSE', 'GND', 'supply sense, bottom (10k: full scale 36 V)')
C(SH, 325.12, 93.98, 'C27', '100n', 'VSENSE', 'GND', 'supply sense filter')

S.write(HERE, 'can.kicad_sch', 'CAN translator rev A')
os.makedirs(os.path.join(HERE, 'build'), exist_ok=True)
with open(os.path.join(HERE, 'build', 'intended_nets.json'), 'w') as f:
    json.dump(S.intended_nets(), f, indent=0, sort_keys=True)
print('wrote %d parts on %d sheets' % (sum(len(v) for v in S.parts.values()), len(S.sheets)))
