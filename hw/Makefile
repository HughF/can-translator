# CAN translator rev A. See README.md.
#   make sch      regenerate the schematic (OVERWRITES can*.kicad_sch), ERC, netlist check
#   make place    unrouted board build/placed.kicad_pcb + picture
#   make layout   place, route, finish, silk -> can.kicad_pcb  (OVERWRITES it)
#   make drc      DRC (refilled, with parity) + via-in-pad / corner / pad-edge checks
#   make fab      fab/: gerbers zip, JLC BOM and CPL
#   make sync     after a part swap that keeps footprint and nets: copy values and part
#                 numbers from the schematic to can.kicad_pcb without re-routing, then DRC
#   make cost     price the BOM for 5 boards
#   make render   renders/
TOOLS  := ../../kicad-scripted-pcb/tools
PYTHON ?= python3
KRT_PY ?= $(HOME)/tools/krt-venv/bin/python
B      := build
Q      := 2>&1 | grep -v 'assert\|Debug' || true
LAYERS := F.Cu,In1.Cu,In2.Cu,B.Cu

.PHONY: sch place layout drc fab cost render sync
sch:
	@mkdir -p $(B)
	sh mk_sch.sh
place: sch
	$(PYTHON) build_pcb.py $(B)/placed.kicad_pcb $(Q)
	cp can.kicad_pro $(B)/placed.kicad_pro
	W=1600 sh $(TOOLS)/render.sh $(B)/placed.kicad_pcb $(B)/placed.png F.Cu,F.Fab,F.CrtYd,Edge.Cuts
layout: place
	KRT_PY=$(KRT_PY) ./krt_route.sh $(B)/placed.kicad_pcb $(B)/krt_routed.kicad_pcb
	$(PYTHON) finish.py $(B)/krt_routed.kicad_pcb can.kicad_pcb $(Q)
	$(MAKE) drc
drc:
	@$(PYTHON) $(TOOLS)/grade.py $(CURDIR)/can.kicad_pcb --parity --json $(B)/drc.json
fab:
	@mkdir -p fab $(B)/gerber
	kicad-cli pcb export gerbers --check-zones --no-protel-ext -o $(B)/gerber/ \
		--layers $(LAYERS),F.SilkS,B.SilkS,F.Mask,B.Mask,F.Paste,B.Paste,Edge.Cuts can.kicad_pcb >/dev/null
	kicad-cli pcb export drill --format excellon --excellon-separate-th -o $(B)/gerber/ can.kicad_pcb >/dev/null
	cd $(B)/gerber && zip -q -FS ../../fab/can-gerbers.zip *
	kicad-cli sch export bom --fields 'Reference,Value,Footprint,LCSC,MPN,Manufacturer,$${DNP},$${EXCLUDE_FROM_BOM}' \
		--labels 'Reference,Value,Footprint,LCSC,MPN,Manufacturer,DNP,ExcludeFromBOM' \
		-o $(B)/bom_raw.csv can.kicad_sch >/dev/null
	$(PYTHON) $(TOOLS)/jlc_export.py --pcb can.kicad_pcb --bom $(B)/bom_raw.csv --out fab --name can --with-tht --skip J1
	# J1 is not a JLC part: bought separately, soldered by hand
	echo 'J1,J1,Amphenol_ATM13-12PA_Flange_Horizontal,,ATM13-12PA-BM03' >> fab/can-hand-solder.csv
cost: fab
	$(PYTHON) $(TOOLS)/jlc_cost.py fab/can-bom-jlc.csv --boards 5
render:
	@mkdir -p renders
	W=1600 sh $(TOOLS)/render.sh can.kicad_pcb renders/top.png F.Cu,F.SilkS,F.Mask,Edge.Cuts
	W=1600 sh $(TOOLS)/render.sh can.kicad_pcb renders/bottom.png B.Cu,B.SilkS,B.Mask,Edge.Cuts
	for l in F In1 In2 B; do W=1600 sh $(TOOLS)/render.sh can.kicad_pcb renders/copper_$$l.png $$l.Cu,Edge.Cuts; done
	kicad-cli pcb render --side top -o renders/3d_top.png can.kicad_pcb >/dev/null
	kicad-cli pcb render --side bottom -o renders/3d_bottom.png can.kicad_pcb >/dev/null
sync: sch
	$(PYTHON) sync_fields.py $(Q)
	$(MAKE) drc
