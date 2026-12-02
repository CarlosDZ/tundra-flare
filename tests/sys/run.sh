#!/bin/sh
export ASAN_OPTIONS=detect_leaks=0
rc=0
for t in tests/sys/t-*.sh; do
	echo "# $t"
	dbus-run-session -- sh "$t" || rc=1
done
exit $rc

