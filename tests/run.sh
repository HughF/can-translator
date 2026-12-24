#!/bin/sh
# Regression tests for the rule compiler and interpreter. Run from anywhere.
cd "$(dirname "$0")" || exit 1
CANTR=${CANTR:-../host/cantr}
fail=0
for ctr in cases/*.ctr; do
	n=${ctr%.ctr}
	if $CANTR sim "$ctr" "$n.log" 2>/dev/null | diff -u "$n.expect" - >/tmp/cantr_diff.$$; then
		echo "ok    $n"
	else
		echo "FAIL  $n"; cat /tmp/cantr_diff.$$; fail=1
	fi
done
rm -f /tmp/cantr_diff.$$
for ctr in errors/*.ctr; do
	want=$(sed -n '1s/^# expect: //p' "$ctr")
	got=$($CANTR check "$ctr" 2>&1)
	if [ $? -ne 0 ] && printf '%s' "$got" | grep -qF -- "$want"; then
		echo "ok    $ctr"
	else
		echo "FAIL  $ctr: wanted an error containing \"$want\", got: $got"; fail=1
	fi
done
for ctr in ../examples/*.ctr; do
	$CANTR check "$ctr" >/dev/null || { echo "FAIL  $ctr does not compile"; fail=1; }
done
exit $fail
