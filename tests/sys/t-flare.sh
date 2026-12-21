#!/bin/sh
B=$(pwd)
fail=0
pass=0
ok() {
	pass=$((pass + 1))
	echo "ok - $1"
}
not_ok() {
	fail=$((fail + 1))
	echo "not ok - $1"
}
check() {
	desc=$1
	shift
	if "$@" >/dev/null 2>&1; then ok "$desc"; else not_ok "$desc"; fi
}
waits() {
	i=0
	until "$@" >/dev/null 2>&1 || [ "$i" -gt 50 ]; do
		i=$((i + 1))
		sleep 0.1
	done
	"$@" >/dev/null 2>&1
}

WORK=$(mktemp -d /tmp/flare-test.XXXXXX)
export FLARE_NETD=$WORK/network.socket FLARE_POLICY=$WORK/policy FLARE_HEADLESS=1
export FLARE_ASKPASS=$WORK/tundra-flare.socket
cat >"$FLARE_POLICY" <<EOP
dbus {
	colors = accent warn
	life = 2
	weight = 0 100
}

networkd {
	colors = warn alert
	weight = 0 140
	locked = show
}
EOP

python3 - "$FLARE_NETD" "$WORK/replies" <<'EOP' &
import os, socket, sys
path, log = sys.argv[1], sys.argv[2]
s = socket.socket(socket.AF_UNIX)
s.bind(path)
s.listen(4)
alert = ("ALERT 7 casa alert 111/8 stop by tundra-blueice-arp on enp8s0 ts 1.0 "
         "reply force,disconnect info case D -- gateway impersonation\n")
while True:
    c, _ = s.accept()
    f = c.makefile("rw")
    for line in f:
        line = line.strip()
        if line == "SUBSCRIBE":
            f.write("OK\n")
        elif line == "ALERTS":
            f.write(alert + "OK\n")
        elif line.startswith("ALERT-REPLY "):
            open(log, "a").write(line + "\n")
            _, i, how = line.split()
            f.write("OK\nevent alert-closed %s %s\n" % (i, how))
        f.flush()
EOP
fake=$!
i=0
while [ ! -S "$FLARE_NETD" ] && [ $i -lt 50 ]; do
	i=$((i + 1))
	sleep 0.1
done

dbus-monitor --session "type='signal',interface='org.freedesktop.Notifications'" \
	>"$WORK/signals" 2>/dev/null &
mon=$!
mkfifo "$WORK/in"
"$B/build/test/tundra-flare" <"$WORK/in" >"$WORK/out" 2>"$WORK/err" &
flare=$!
exec 3>"$WORK/in"

last() {
	awk '/^notices/ { block = "" } { block = block $0 "\n" } END { printf "%s", block }' "$WORK/out"
}
shows() {
	last | grep -q "$1"
}
hides() {
	! last | grep -q "$1"
}
line_is() {
	last | sed -n "$1p" | grep -q "$2"
}
header() {
	last | head -n 1 | grep -q "$1"
}
signal() {
	grep -A3 "member=$1" "$WORK/signals" | grep -q "$2"
}
sent() {
	notify "$@" | grep -q '^u [1-9]'
}
notify() {
	busctl --user call org.freedesktop.Notifications \
		/org/freedesktop/Notifications org.freedesktop.Notifications Notify \
		-- "susssasa{sv}i" app 0 "" "$@"
}

check "the pending alert of networkd, asked at start" \
	waits shows "^notice [0-9]* networkd 108 alert tundra-blueice-arp on enp8s0|gateway impersonation|force,disconnect$"
check "D-Bus is served" waits busctl --user status org.freedesktop.Notifications
check "a notice" sent Hello there 0 0 -1
check "shows after the urgent alert" \
	waits line_is 3 "^notice [0-9]* dbus 0 accent Hello|there|$"
check "and goes when its life ends" waits hides Hello
check "and its program is told it expired" \
	waits signal NotificationClosed "uint32 1"

notify Call "" 4 yes Accept no Decline 1 urgency y 2 -1 >/dev/null
check "a critical one with two actions" \
	waits shows "^notice [0-9]* dbus 100 accent Call||Accept,Decline$"
echo attend >&3
check "Super + A goes to the urgent alert, which has options" \
	waits header "^notices 2 focus [1-9]"
echo "answer 1" >&3
check "1 answers force to networkd" waits grep -qx "ALERT-REPLY 7 force" "$WORK/replies"
check "and the alert goes" waits header "^notices 1 focus 0"
echo attend >&3
echo "answer 2" >&3
check "2 invokes the action no" waits signal ActionInvoked 'string "no"'

echo lock >&3
waits header "^notices 0"
notify Mail "" 0 0 -1 >/dev/null
sleep 0.5
check "locked, a mail does not show" header "^notices 0"
sleep 2
echo unlock >&3
check "unlocked, it shows: its life did not run while hidden" \
	waits shows "Mail||"

exec 3>&-
FLARE_PROBE=inet "$B/build/test/tundra-flare" </dev/null >/dev/null 2>"$WORK/probe"
check "confined: no socket but AF_UNIX" grep -qx "probe inet refused" "$WORK/probe"
FLARE_PROBE=exec "$B/build/test/tundra-flare" </dev/null >/dev/null 2>&1
check "and running a program kills it" test "$?" = 159
kill $flare $mon $fake 2>/dev/null
wait $flare 2>/dev/null
grep -v "^$" "$WORK/err" | sed 's/^/# /'
rm -rf "$WORK"
printf '# %d passed, %d failed\n' "$pass" "$fail"
[ "$fail" -eq 0 ]

