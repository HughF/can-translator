set -e
cd "$(dirname "$0")"
T=../../kicad-scripted-pcb/tools
python3 gen_lib.py
python3 gen_fp.py
python3 gen_capture.py
kicad-cli sch upgrade --force can.kicad_sch >/dev/null
python3 setup_rules.py
kicad-cli sch erc --severity-all --units mm --exit-code-violations -o build/erc.rpt can.kicad_sch
grep "ERC messages" build/erc.rpt
kicad-cli sch export netlist --format kicadsexpr -o build/can.net can.kicad_sch >/dev/null
python3 $T/check_netlist.py build/can.net build/intended_nets.json
kicad-cli sch export pdf -o build/sch.pdf can.kicad_sch >/dev/null
pdftoppm -r 80 -png build/sch.pdf build/sch
