#!/usr/bin/env python3
"""Write README.md from README.in.md, filling in the MCU pin table from build/can.net (make sch first)."""
import os
import re
os.chdir(os.path.dirname(os.path.abspath(__file__)))
net = open('build/can.net').read()
names = dict(x.split(' ', 1) for x in re.search(r'PINS\s*=\s*"""(.*?)"""', open('gen_lib.py').read(), re.S).group(1).replace('\n', '').split('|') if x.strip())
pins = {}
for blk in re.split(r'\(net\s*\(code', net[net.find('(nets'):])[1:]:
    n = re.search(r'\(name "([^"]*)"', blk).group(1)
    for r, p in re.findall(r'\(ref "([^"]+)"\)\s*\(pin "([^"]+)"', blk):
        if r == 'U1':
            pins[p] = '-' if n.startswith('unconnected') else n.split('/')[-1]
assert len(pins) == 64 and len(names) == 64
rows = ['| Pin | Name | Net | Pin | Name | Net |', '|---|---|---|---|---|---|']
for i in range(1, 33):
    j = i + 32
    rows.append('| %d | %s | %s | %d | %s | %s |' % (i, names[str(i)], pins[str(i)], j, names[str(j)], pins[str(j)]))
t = open('README.in.md').read().replace('@PINTABLE@', '\n'.join(rows))
open('README.md', 'w').write(t)
