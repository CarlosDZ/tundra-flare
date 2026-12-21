#!/bin/sh
B=$(pwd)
BO=$BOREALIS_DEV
if [ -z "$BO" ] || [ ! -x "$BO/build/test/tundra-borealis" ]; then
	echo "# no test build of tundra-borealis; skipped"
	exit 0
fi
fail=0
pass=0
check() {
	desc=$1
	shift
	if "$@" >/dev/null 2>&1; then
		pass=$((pass + 1))
		echo "ok - $desc"
	else
		fail=$((fail + 1))
		echo "not ok - $desc"
	fi
}
waits() {
	i=0
	until "$@" >/dev/null 2>&1 || [ "$i" -gt 50 ]; do
		i=$((i + 1))
		sleep 0.1
	done
	"$@" >/dev/null 2>&1
}

WORK=$(mktemp -d /tmp/flare-screen.XXXXXX)
export XDG_RUNTIME_DIR=$WORK HOME=$WORK/home XDG_CONFIG_HOME=$WORK/home/.config
export WAYLAND_DISPLAY=wayland-0 WLR_BACKENDS=headless WLR_RENDERER=pixman
export WLR_LIBINPUT_NO_DEVICES=1
export FLARE_NETD=$WORK/network.socket FLARE_POLICY=$WORK/policy
export FLARE_ASKPASS=$WORK/tundra-flare.socket
FLARE_ASKPASS_EXE=$(readlink -f "$B/build/test/tundra-askpass")
export FLARE_ASKPASS_EXE
mkdir -p "$XDG_CONFIG_HOME/tundra"
printf 'ui = /usr/share/fonts/TTF/DejaVuSansMono.ttf\n' >"$XDG_CONFIG_HOME/tundra/fonts"
printf 'dbus {\n\tlife = 2\n}\n\nnetworkd {\n\tcolors = warn alert\n\tlife = attended\n\toptions = yes\n}\n' >"$FLARE_POLICY"
export TUNDRA_FLARE_ART=$B/build/art TUNDRA_BOREALIS_ART=$B/build/test/art
FLARE_BOREALIS=$(readlink -f "$BO/build/test/tundra-borealis")
FLARE_SESSION=$(cat /proc/$$/comm) FLARE_SESSION_UID=$(id -u)
export FLARE_BOREALIS FLARE_SESSION FLARE_SESSION_UID
ASK=$BO/build/test/tools/ask

python3 - "$FLARE_NETD" "$WORK/replies" <<'EOP' &
import socket, sys
path, log = sys.argv[1], sys.argv[2]
s = socket.socket(socket.AF_UNIX)
s.bind(path)
s.listen(4)
alert = ("ALERT 7 casa alert 111/8 stop by tundra-blueice-arp on enp8s0 ts 1.0 "
         "reply force,disconnect info case D -- gateway impersonation\n")
pending = True
while True:
    c, _ = s.accept()
    f = c.makefile("rw")
    for line in f:
        line = line.strip()
        if line == "SUBSCRIBE":
            f.write("OK\n")
        elif line == "ALERTS":
            f.write((alert if pending else "") + "OK\n")
        elif line.startswith("ALERT-REPLY "):
            open(log, "a").write(line + "\n")
            _, i, how = line.split()
            pending = False
            f.write("OK\nevent alert-closed %s %s\n" % (i, how))
        f.flush()
EOP
fake=$!
i=0
while [ ! -S "$FLARE_NETD" ] && [ $i -lt 50 ]; do
	i=$((i + 1))
	sleep 0.1
done

flare() {
	"$ASK" flare | grep -q "^flare $1"
}
typed() {
	for k in "$@"; do
		"$ASK" key "$k" down >/dev/null
		"$ASK" key "$k" up >/dev/null
	done
}

TUNDRA_BOREALIS_FLARE="$B/build/test/tundra-flare" \
	"$BO/build/test/tundra-borealis" 2>"$WORK/borealis.log" &
bo=$!

check "borealis starts flare, which shows the pending alert" \
	waits flare "client=1 bound=1 surfaces=1 keyboard=0"
card() {
	"$ASK" cards | awk -v f="$1" '$1 == "card" && $2 == 0 { print $f }'
}
cards() {
	"$ASK" cards | grep -c "^card "
}
in_place() {
	[ "$(card 3)" = 952 ] && [ "$(card 4)" = 38 ]
}
check "borealis rings it, 8 px under the header and from the side" \
	waits in_place
check "20 lines wide" [ "$(card 5)" = 320 ]
check "dim without the keyboard" [ "$(card 7)" = 55 ]
d1=$(card 8)
sleep 0.6
check "and, being red, its border blinks" [ "$(card 8)" != "$d1" ]
"$ASK" key 125 down >/dev/null
typed 30
"$ASK" key 125 up >/dev/null
check "Super + A gives it the keyboard, the alert having options" \
	waits flare "client=1 bound=1 surfaces=1 keyboard=1"
shines() {
	[ "$(card 7)" = 125 ] && [ "$(card 8)" = 0 ]
}
check "its border shines and stops blinking" waits shines
typed 3
check "2 answers disconnect to networkd" \
	waits grep -qx "ALERT-REPLY 7 disconnect" "$WORK/replies"
check "the alert goes, and the keyboard with it" \
	waits flare "client=1 bound=1 surfaces=0 keyboard=0"
check "and its ring with it" [ "$(cards)" = 0 ]
check "a notice of D-Bus" busctl --user call org.freedesktop.Notifications \
	/org/freedesktop/Notifications org.freedesktop.Notifications Notify \
	-- "susssasa{sv}i" app 0 "" Hello there 0 0 -1
check "shows" waits flare "client=1 bound=1 surfaces=1"
sliding() {
	x=$(card 3)
	[ -n "$x" ] && [ "$x" -gt 952 ]
}
check "sliding in from the right" waits sliding
check "to its place" waits in_place
check "and goes when its life ends" waits flare "client=1 bound=1 surfaces=0"

mkfifo "$WORK/gate"
sh -c "(read go <'$WORK/gate'; exec '$FLARE_ASKPASS_EXE' 'the key of my store' \
	>'$WORK/got') & exec '$BO/build/test/tools/client' window term" \
	>/dev/null 2>&1 &
term=$!
waits sh -c "'$ASK' windows | grep -q ' term '"
sleep 0.2
echo go >"$WORK/gate"
check "the card of a window that runs tundra-askpass takes the keyboard" \
	waits flare "client=1 bound=1 surfaces=1 keyboard=1"
typed 30 48 46 28
got() {
	[ "$(cat "$WORK/got")" = abc ]
}
check "what is typed reaches it" waits got
check "and the keyboard goes back" \
	waits flare "client=1 bound=1 surfaces=0 keyboard=0"
mkfifo "$WORK/gate2"
sh -c "(read go <'$WORK/gate2'; exec '$FLARE_ASKPASS_EXE' 'the key of my store' \
	>/dev/null) & exec '$BO/build/test/tools/client' window other" \
	>/dev/null 2>&1 &
other=$!
waits sh -c "'$ASK' windows | grep -q ' other '"
"$ASK" key 125 down >/dev/null
typed 3 2
"$ASK" key 125 up >/dev/null
on21() {
	[ "$("$ASK" focus | awk '$1 == "focus" { print $4 }')" = 21 ]
}
waits on21
sleep 0.2
echo go >"$WORK/gate2"
check "on another canvas, it shows without the keyboard" \
	waits flare "client=1 bound=1 surfaces=1 keyboard=0"
sleep 0.3
check "and stays so" flare "client=1 bound=1 surfaces=1 keyboard=0"
"$ASK" key 125 down >/dev/null
typed 30
"$ASK" key 125 up >/dev/null
check "until Super + A" waits flare "client=1 bound=1 surfaces=1 keyboard=1"
typed 1
check "where Esc cancels it" waits flare "client=1 bound=1 surfaces=0 keyboard=0"
kill $term $other 2>/dev/null

WAYLAND_DISPLAY=wayland-0 "$B/build/test/tundra-flare" 2>"$WORK/hand" </dev/null
check "flare run on WAYLAND_DISPLAY is refused" test "$?" = 1
check "for not having the socket of borealis" grep -q "no WAYLAND_SOCKET" "$WORK/hand"
python3 - "$B/build/test/tundra-flare" "$WORK/fake" <<'EOP'
import os, socket, subprocess, sys
a, b = socket.socketpair()
env = dict(os.environ, WAYLAND_SOCKET=str(b.fileno()))
with open(sys.argv[2], "w") as err:
    r = subprocess.run([sys.argv[1]], pass_fds=[b.fileno()], env=env,
                       stdin=subprocess.DEVNULL, stderr=err)
err = open(sys.argv[2]).read()
sys.exit(0 if r.returncode == 1 and "not tundra-borealis" in err else 1)
EOP
check "and on the socket of another compositor" test "$?" = 0

kill $bo $fake 2>/dev/null
wait $bo 2>/dev/null
grep -v "listening on\|art:\|no fonts" "$WORK/borealis.log" | sed 's/^/# /' | head -10

refused() {
	log=$WORK/$1.log
	shift
	"$@" "$BO/build/test/tundra-borealis" 2>"$log" &
	bo=$!
	waits grep -q "tundra-flare keeps dying" "$log"
	kill $bo 2>/dev/null
	wait $bo 2>/dev/null
}
printf 'ui = %s/none.ttf\nui.bold = %s/none.ttf\n' "$WORK" "$WORK" \
	>"$XDG_CONFIG_HOME/tundra/fonts"
TUNDRA_BOREALIS_FLARE="$B/build/test/tundra-flare" \
	"$BO/build/test/tundra-borealis" 2>"$WORK/nofont.log" &
bo=$!
check "without its font flare starts all the same" waits flare "client=1 bound=1"
first=$(pgrep -x tundra-flare)
busctl --user call org.freedesktop.Notifications \
	/org/freedesktop/Notifications org.freedesktop.Notifications Notify \
	-- "susssasa{sv}i" app 0 "" Hello there 0 0 -1 >/dev/null 2>&1
check "and shows a notice, without its text" \
	waits flare "client=1 bound=1 surfaces=1"
check "saying so once" [ "$(grep -c 'no ui font' "$WORK/nofont.log")" = 1 ]
waits flare "client=1 bound=1 surfaces=0"
"$FLARE_ASKPASS_EXE" 'the key of my store' >/dev/null 2>&1
echo $? >"$WORK/nofont.rc"
check "but a card that asks is not shown without saying what for" \
	[ "$(cat "$WORK/nofont.rc")" = 1 ]
check "nothing is drawn for it" flare "client=1 bound=1 surfaces=0"
check "and flare says so" grep -q "no text to show what .* asks, cancelled" \
	"$WORK/nofont.log"
sleep 0.5
alive() {
	[ -n "$first" ] && [ "$(pgrep -x tundra-flare)" = "$first" ]
}
check "and it does not die" alive
kill $bo 2>/dev/null
wait $bo 2>/dev/null
printf 'ui = /usr/share/fonts/TTF/DejaVuSansMono.ttf\n' \
	>"$XDG_CONFIG_HOME/tundra/fonts"

refused session env -u FLARE_SESSION \
	TUNDRA_BOREALIS_FLARE="$B/build/test/tundra-flare"
check "borealis not started by icegate cannot run flare" \
	grep -q "not started by tundra-icegate, refused" "$WORK/session.log"
refused package env TUNDRA_BOREALIS_FLARE="$B/tundra-flare"
check "nor the flare of the package, which ignores the test settings" \
	grep -q "not tundra-borealis, refused" "$WORK/package.log"
rm -rf "$WORK"
printf '# %d passed, %d failed\n' "$pass" "$fail"
[ "$fail" -eq 0 ]

