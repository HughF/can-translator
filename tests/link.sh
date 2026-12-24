#!/bin/sh
# End-to-end test of the PC tool against cantr-simdev (the firmware core on a
# pseudo-terminal). No hardware needed. Run from anywhere.
cd "$(dirname "$0")" || exit 1
H=../host
W=$(mktemp -d)
trap 'kill $DEV 2>/dev/null; rm -rf "$W"' EXIT
fail=0
check() { # name, condition already evaluated as $?
	if [ "$2" -eq 0 ]; then echo "ok    $1"; else echo "FAIL  $1"; fail=1; fi
}

mkfifo "$W/in"
start_dev() {
	$H/cantr-simdev --store "$W/store" --link "$W/port" <"$W/in" >>"$W/can" 2>>"$W/log" &
	DEV=$!
	exec 3>"$W/in"
	for i in 1 2 3 4 5 6 7 8 9 10; do [ -e "$W/port" ] && break; sleep 0.1; done
}
start_dev
export CANTR_PORT="$W/port"

$H/cantr status >"$W/out" 2>&1; grep -q "no configuration stored" "$W/out"
check "blank module reports no configuration" $?

echo "can0 123#11" >&3; sleep 0.2
! grep -q "^can" "$W/can"
check "blank module forwards nothing" $?

$H/cantr upload cases/gearbox.ctr >"$W/out" 2>&1; grep -q "stored .* and running" "$W/out"
check "upload" $?

$H/cantr download -o "$W/back.ctr" >/dev/null 2>&1 && cmp -s "$W/back.ctr" cases/gearbox.ctr
check "download returns the same text" $?

: >"$W/can"
echo "can0 1A0#1122334455667788" >&3
echo "can1 3E8#0700000000000000" >&3
echo "can1 7FF#00" >&3
sleep 0.3
grep -q "^can1 4B0#1122334455667788$" "$W/can" && grep -q "^can0 540#5200000000000052$" "$W/can" &&
	grep -q "^out1 on$" "$W/can" && ! grep -q "7FF" "$W/can"
check "module translates (ID change, map, output, drop)" $?

echo "can0 280#0064401F00000000" >&3; sleep 0.2
$H/cantr vars cases/gearbox.ctr >"$W/out" 2>&1
grep -q "^rpm  *2000 " "$W/out" && grep -q "^gear  *7 " "$W/out"
check "vars shows live values" $?

grep -q "^can1 0C9#003E80FF" "$W/can"
check "timed message is generated while the engine message is fresh" $?

( sleep 0.3; echo "can0 1A0#AA" >&3; echo "can1 3E8#0300000000000000" >&3 ) &
$H/cantr monitor --tx -t 1 >"$W/out" 2>/dev/null; wait $!
grep -q " can0 1A0#AA$" "$W/out" && grep -q " can1 4B0#AA T$" "$W/out" && grep -q " can1 3E8#0300000000000000$" "$W/out"
check "monitor shows received and sent frames" $?

( sleep 0.3; for i in 1 2 3; do echo "can0 1A0#0$i"; sleep 0.1; done >&3 ) &
$H/cantr monitor --ids -t 1 >"$W/out" 2>/dev/null; wait $!
grep -q "^ a   1A0  *3 .*X" "$W/out"
check "monitor --ids counts frames and flags changing bytes" $?

: >"$W/can"
$H/cantr send b 123#DEAD >/dev/null 2>&1; sleep 0.1; grep -q "^can1 123#DEAD$" "$W/can"
check "send" $?

$H/cantr status >"$W/out" 2>&1; grep -q "^translating" "$W/out" && grep -q "bus a: 500000 bit/s, normal" "$W/out"
check "status while running" $?

# restart: the configuration must survive
echo quit >&3; wait $DEV; rm -f "$W/port"; start_dev
$H/cantr status >"$W/out" 2>&1; grep -q "^translating" "$W/out"
check "configuration survives a restart" $?

# damage one byte of the stored rules: the module must refuse to run them
echo quit >&3; wait $DEV; rm -f "$W/port"
printf '\125' | dd of="$W/store" bs=1 seek=60 conv=notrunc 2>/dev/null
start_dev
$H/cantr status >"$W/out" 2>&1; grep -q "NOT translating: stored configuration refused: CRC mismatch" "$W/out"
check "damaged store is refused at start-up" $?
: >"$W/can"; echo "can0 1A0#01" >&3; sleep 0.2; ! grep -q "^can" "$W/can"
check "module with a refused configuration forwards nothing" $?

$H/cantr erase >/dev/null 2>&1 && $H/cantr status 2>&1 | grep -q "no configuration stored"
check "erase" $?

$H/cantr upload errors/unknown_var.ctr >"$W/out" 2>&1; [ $? -ne 0 ] && grep -q "line 4" "$W/out"
check "a file that does not compile is not sent" $?

echo quit >&3
exit $fail
