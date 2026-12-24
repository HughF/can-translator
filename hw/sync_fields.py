#!/usr/bin/env python3
"""Copy part values and the LCSC, MPN, Manufacturer and Description fields from the schematic to can.kicad_pcb, in place.

For a part swap that keeps the footprint and the nets (a second source, a Basic part in place
of an Extended one). It does not move or re-route anything, so the accepted board stays as it
is. Run `make sch` first, then this, then `make drc`: the parity check must be clean again.
"""
import csv, io, os, subprocess, sys
import pcbnew
FIELDS = ['LCSC', 'MPN', 'Manufacturer', 'Description']
HERE = os.path.dirname(os.path.abspath(__file__))
out = subprocess.run(['kicad-cli', 'sch', 'export', 'bom', '--fields', 'Reference,Value,' + ','.join(FIELDS),
                      '--labels', 'Reference,Value,' + ','.join(FIELDS), '-o', '/dev/stdout',
                      os.path.join(HERE, 'can.kicad_sch')], capture_output=True, text=True, check=True).stdout
want = {r['Reference']: r for r in csv.DictReader(io.StringIO(out[out.index('"Reference"'):]))}
pcb = os.path.join(HERE, 'can.kicad_pcb')
board = pcbnew.LoadBoard(pcb)
changed = 0
for fp in board.GetFootprints():
    w = want.get(fp.GetReference())
    if not w:
        continue
    if fp.GetValue() != w['Value']:
        print('%-5s value %s -> %s' % (fp.GetReference(), fp.GetValue(), w['Value']))
        fp.SetValue(w['Value'])
        changed += 1
    for f in FIELDS:
        if fp.HasField(f) and fp.GetFieldText(f) != w[f]:
            print('%-5s %s  %s -> %s' % (fp.GetReference(), f, fp.GetFieldText(f), w[f]))
            fp.SetField(f, w[f])
            changed += 1
if changed:
    pcbnew.SaveBoard(pcb, board)
print('%d fields changed' % changed)
