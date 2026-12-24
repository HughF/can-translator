#!/usr/bin/env bash
# Route the CAN translator with KiCadRoutingTools (copy of the kicad-scripted-pcb recipe).
#
#   ./krt_route.sh [in.kicad_pcb [out.kicad_pcb]]
#
# 1 signals, 1b fine-grid repair, 2 planes (GND In1, +3V3 In2) and weld, 2b repair loop,
# 3 tidy / chamfer, 4 grade. One router at a time, under nice -n 19.
# Each run works in a fresh directory build/krt.XXXXXX and deletes nothing.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
TOOLS=$HERE/../../kicad-scripted-pcb/tools
KRT=${KRT:-$HOME/tools/KiCadRoutingTools}
PY=${KRT_PY:-$HOME/tools/krt-venv/bin/python}
KPY=${PCBNEW_PY:-python3}

NAME=can
LAYERS="F.Cu In1.Cu In2.Cu B.Cu"
COSTS="1.0 3.0 3.0 1.0"
PLANES=(GND +3V3)
PLANE_LAYERS=(In1.Cu In2.Cu)
PLANE_WIDTHS=(0.25 0.25)
POWER=(--power-nets +5V /VBUS /VPROT /power/VIN_F --power-nets-widths 0.5 0.5 0.6 0.8)
RULES="--clearance 0.15 --track-width 0.2 --via-size 0.6 --via-drill 0.3"

IN=$(realpath "${1:-$HERE/build/placed.kicad_pcb}")
OUT=$(realpath -m "${2:-$HERE/build/krt_routed.kicad_pcb}")
[ "$IN" != "$OUT" ] || { echo "refusing to write over the input"; exit 1; }
[ -f "$KRT/py_router/route.py" ] || { echo "KiCadRoutingTools not found at $KRT"; exit 1; }
W=$(mktemp -d "$HERE/build/krt.XXXXXX")
echo "work directory $W"
cp "$IN" "$W/in.kicad_pcb"
pro() { for e in kicad_pro kicad_dru; do [ ! -f "$HERE/$NAME.$e" ] || cp "$HERE/$NAME.$e" "$W/$1.$e"; done; }
for s in in p1 p1b p2a p2w p2 p3 p4; do pro $s; done
cd "$W"
# the router may otherwise rip up and redraw the copper build_pcb.py drew
export KICAD_RIP_PREEXISTING=0
R="nice -n 19 $PY $KRT/py_router/route.py"
COMMON="--no-bga-zones $RULES --layers $LAYERS --escalation off --same-net-pad-clearance 0.15"
# these are drawn completely by build_pcb.py; given to the router they may be redrawn narrower
DRAWN=(/VIN /power/VBUCK /io/OUT1_J /io/OUT2_J)
EXCL=(); for n in "${DRAWN[@]}"; do EXCL+=("!$n"); done; for n in "${PLANES[@]}"; do EXCL+=("!$n"); done
quiet() { grep -v "assert\|Debug" | sed 's/^/    /'; }
summary() { grep -E "Single-ended|Multi-point:" "$1" | tail -2 | sed 's/^ */    /' || true; }

echo "1/4 signals"
$R in.kicad_pcb p1.kicad_pcb --nets '*' "${EXCL[@]}" $COMMON --layer-costs $COSTS --grid-step 0.05 \
    --ordering inside_out "${POWER[@]}" > p1.log 2>&1 || true; summary p1.log
[ -f p1.kicad_pcb ] || { echo "the router wrote no board: see $W/p1.log"; exit 1; }
echo "1b repair (fine grid, all layers)"
$R p1.kicad_pcb p1b.kicad_pcb --nets '*' "${EXCL[@]}" $COMMON --layer-costs 1.0 1.0 1.0 1.0 --grid-step 0.025 \
    "${POWER[@]}" > p1b.log 2>&1 || true; summary p1b.log
[ -f p1b.kicad_pcb ] || cp p1.kicad_pcb p1b.kicad_pcb

echo "2/4 planes"
nice -n 19 $PY $KRT/py_router/route_planes.py p1b.kicad_pcb p2a.kicad_pcb --nets "${PLANES[@]}" \
    --plane-layers "${PLANE_LAYERS[@]}" $RULES --same-net-pad-clearance 0.15 --skip-existing-zones > p2a.log 2>&1 || true
[ -f p2a.kicad_pcb ] || cp p1b.kicad_pcb p2a.kicad_pcb
$R p2a.kicad_pcb p2w.kicad_pcb --nets "${PLANES[@]}" $COMMON --layer-costs $COSTS --grid-step 0.05 --max-ripup 0 \
    --power-nets "${PLANES[@]}" --power-nets-widths "${PLANE_WIDTHS[@]}" > p2w.log 2>&1 || true; summary p2w.log
[ -f p2w.kicad_pcb ] || cp p2a.kicad_pcb p2w.kicad_pcb
echo "2b repair loop"
KRT=$KRT KRT_PY=$PY $KPY "$TOOLS/krt_repair.py" p2w.kicad_pcb p2.kicad_pcb --project "$HERE/$NAME.kicad_pro" \
    --skip "${PLANES[@]}" "${DRAWN[@]}" --work "$W/repair" -- $COMMON --layer-costs 1.0 1.0 1.0 1.0 --grid-step 0.025 "${POWER[@]}" 2>&1 | quiet

echo "3/4 tidy and chamfer"
$KPY "$TOOLS/clean_tracks.py" p2.kicad_pcb p3.kicad_pcb 0.2 2>&1 | quiet
$KPY "$TOOLS/miter_corners.py" p3.kicad_pcb p4.kicad_pcb 2>&1 | quiet
$KPY "$TOOLS/extend_into_pads.py" p4.kicad_pcb p5.kicad_pcb 2>&1 | quiet
cp "$HERE/$NAME.kicad_pro" p5.kicad_pro
$KPY "$HERE/destair.py" p5.kicad_pcb p6.kicad_pcb 2>&1 | quiet
# leftover crumbs of the router's plane weld
cp "$HERE/$NAME.kicad_pro" "${OUT%.kicad_pcb}.kicad_pro"
$KPY "$TOOLS/drop_dangling.py" p6.kicad_pcb "$OUT" GND +3V3 +5V /VBUS 2>&1 | quiet
cp "$HERE/$NAME.kicad_pro" "${OUT%.kicad_pcb}.kicad_pro"
echo "4/4 grade"
$KPY "$TOOLS/grade.py" "$OUT" --project "$HERE/$NAME.kicad_pro" 2>&1 | quiet
echo "wrote $OUT"
