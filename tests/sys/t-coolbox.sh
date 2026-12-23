#!/bin/sh
B=$(pwd)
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

if ! command -v python3 >/dev/null; then
	echo "# no python3; coolbox skipped"
	exit 0
fi

WORK=$(mktemp -d /tmp/flare-coolbox.XXXXXX)
SOCK=$WORK/tundra-flare.socket
export FLARE_ASKPASS=$SOCK FLARE_HEADLESS=1
export FLARE_COOLBOX_EXE="$(readlink -f "$(command -v python3)")"
export FLARE_BOREALIS="$FLARE_COOLBOX_EXE"
export FLARE_NETD=$WORK/network.socket FLARE_POLICY=$WORK/policy
: >"$FLARE_POLICY"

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
is() {
	[ "$(cat "$1" 2>/dev/null)" = "$2" ]
}
coolbox() {
	log=$WORK/$1
	shift
	rm -f "$log"
	python3 - "$SOCK" "$log" "$@" <<'EOP' &
import os, socket, sys, time
path, log = sys.argv[1], sys.argv[2]
names = ["devel/git", "devel/gitlab", "mail"]
steps = sys.argv[3:]
if steps and steps[0] == "fork":
    steps = steps[1:]
    child = os.fork()
    if child:
        os.waitpid(child, 0)
        sys.exit(0)
s = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
s.connect(path)
heard = []
for step in steps:
    if step.startswith("pid:"):
        with open(step[4:] + ".tmp", "w") as f:
            f.write(str(os.getpid()))
        os.rename(step[4:] + ".tmp", step[4:])
    elif step.startswith("send:"):
        s.send(step[5:].encode().decode("unicode_escape").encode())
    elif step.startswith("wait:"):
        while not os.path.exists(step[5:]):
            time.sleep(0.05)
    elif step == "recv":
        m = s.recv(4096)
        heard.append(m.decode() if m else "EOF")
    elif step == "bar":
        s.send(b"BAR\n")
        while True:
            m = s.recv(4096)
            if m.startswith(b"QUERY\n"):
                q = m[6:].decode()
                s.send(("LIST\n" + "\n".join(n for n in names if q in n)).encode())
                continue
            heard.append(m.decode() if m else "EOF")
            if not m:
                break
with open(log + ".tmp", "w") as f:
    f.write("|".join(heard))
os.rename(log + ".tmp", log)
EOP
}

check "flare listens" waits test -S "$SOCK"

coolbox bar bar
check "coolbox asks for the bar, which takes the keyboard" \
	waits shows "^notices 1 focus [1-9]"
check "with the names of an empty query" \
	waits shows "^bar [0-9]* waiting 0 pick 1 |devel/git,devel/gitlab,mail$"
echo "type lab" >&3
check "what is typed asks again" \
	waits shows "^bar [0-9]* waiting 0 pick 1 lab|devel/gitlab$"
echo enter >&3
check "Enter types the first label" \
	waits is "$WORK/bar" "$(printf 'PICK 1 type\n|EOF')"
check "and the bar goes" waits shows "^notices 0 focus 0$"

coolbox bar bar
waits shows "^bar [0-9]* waiting 0 pick 1 |devel/git,"
echo "type git" >&3
waits shows "^bar [0-9]* waiting 0 pick 1 git|devel/git,devel/gitlab$"
echo down >&3
check "the arrows choose another" \
	waits shows "^bar [0-9]* waiting 0 pick 2 git|"
echo tab >&3
check "and Tab copies it" waits is "$WORK/bar" "$(printf 'PICK 2 copy\n|EOF')"

coolbox bar bar
waits shows "^bar "
echo "type gi" >&3
echo "type t" >&3
echo enter >&3
check "Enter while typing fast waits for the last list" \
	waits is "$WORK/bar" "$(printf 'PICK 1 type\n|EOF')"

coolbox bar bar
waits shows "^bar "
echo escape >&3
check "Esc says no" waits is "$WORK/bar" "$(printf 'NO\n|EOF')"
waits shows "^notices 0 focus 0$"

coolbox branch "send:ASK branch\ndevel\n2 3" recv
check "a card of a branch says coolbox, the branch and the attempt" \
	waits shows "^ask [0-9]* branch coolbox 2/3 devel|||field 0$"
check "and waits for Super + A" shows "^notices 1 focus 0$"
echo attend >&3
echo "type hunter2" >&3
echo enter >&3
check "what is typed reaches coolbox" \
	waits is "$WORK/branch" "$(printf 'OK\nhunter2')"

coolbox pin "send:ASK pin\ncrypto\n1 3" recv
waits shows "^ask [0-9]* branch-pin coolbox 1/3 crypto|||field 0 digits$"
echo attend >&3
echo "type 12" >&3
echo "type a" >&3
echo "type 3" >&3
check "a PIN takes only digits" waits shows "|field 3 digits$"
echo enter >&3
check "and gives them" waits is "$WORK/pin" "$(printf 'OK\n123')"

coolbox code "send:ASK recovery\ncrypto" recv
check "a recovery code has no attempts, and a field of words" \
	waits shows "^ask [0-9]* recovery coolbox 0/0 crypto|||field 0 words$"
echo attend >&3
echo "type Abacus" >&3
echo "type  " >&3
echo "type  " >&3
echo "type zoo" >&3
echo enter >&3
check "small letters, one space between words" \
	waits is "$WORK/code" "$(printf 'OK\nabacus zoo')"

coolbox usb "send:ASK usb\nwork" "wait:$WORK/plugged" "send:DONE\n" recv
check "the card of a USB has no field" \
	waits shows "^ask [0-9]* usb coolbox 0/0 work|||wait$"
touch "$WORK/plugged"
check "and DONE takes it away" waits shows "^notices 0 focus 0$"
check "with no answer" waits is "$WORK/usb" EOF

coolbox usb "send:ASK usb\nwork" recv
waits shows "^ask [0-9]* usb "
echo attend >&3
echo escape >&3
check "Esc on it says no" waits is "$WORK/usb" "$(printf 'NO\n')"

coolbox previous "send:ASK previous\nusuario\n1 3" recv
check "the previous password of a branch, in a field" \
	waits shows "^ask [0-9]* previous coolbox 1/3 usuario|||field 0$"
echo attend >&3
echo "type old" >&3
echo enter >&3
check "is given as the others" waits is "$WORK/previous" "$(printf 'OK\nold')"

echo "window $$" >&3
coolbox self "send:ASK branch\ndevel\n1 3" recv
check "with no for, a card waits for Super + A" \
	waits shows "^ask [0-9]* branch coolbox 1/3 devel|||field 0$"
check "though coolbox runs inside the window" shows "^notices 1 focus 0$"
echo escape >&3
echo attend >&3
echo escape >&3
waits is "$WORK/self" "$(printf 'NO\n')"

sleep 30 &
ssh=$!
coolbox for "send:ASK branch\ndevel\n1 3\nfor $ssh" recv
check "for a process of the window it takes the keyboard" \
	waits shows "^notices 1 focus [1-9]"
check "and says who it asks for" \
	shows "^ask [0-9]* branch coolbox 1/3 devel||sleep 30|field 0$"
echo "type pass" >&3
echo enter >&3
check "what is typed goes at once" waits is "$WORK/for" "$(printf 'OK\npass')"

echo "window 1" >&3
coolbox other "send:ASK branch\ndevel\n1 3\nfor $ssh" recv
waits shows "^ask [0-9]* branch coolbox 1/3 devel||sleep 30|"
check "for one of another window it waits" shows "^notices 1 focus 0$"
echo attend >&3
echo escape >&3
waits is "$WORK/other" "$(printf 'NO\n')"
kill "$ssh"

echo "window $$" >&3
coolbox nobody "send:ASK branch\ndevel\n1 3\nfor 2147483647" recv
waits shows "^ask [0-9]* branch coolbox 1/3 devel|||"
check "a pid of nobody is no for" shows "^notices 1 focus 0$"
echo attend >&3
echo escape >&3
waits is "$WORK/nobody" "$(printf 'NO\n')"
echo "window 0" >&3

rm -f "$WORK/barpid"
coolbox launched fork bar "pid:$WORK/barpid" "wait:$WORK/done"
waits shows "^bar [0-9]* waiting 0 pick 1 |devel/git,"
echo enter >&3
waits test -s "$WORK/barpid"
coolbox picked "send:ASK branch\ndevel\n1 3\nfor $(cat "$WORK/barpid")" recv
check "what coolbox asks for a bar of borealis just picked takes the keyboard" \
	waits shows "^notices 1 focus [1-9]"
echo "type pass" >&3
echo enter >&3
check "and is answered" waits is "$WORK/picked" "$(printf 'OK\npass')"
touch "$WORK/done"
waits is "$WORK/launched" "$(printf 'PICK 1 type\n|EOF')"

rm -f "$WORK/barpid" "$WORK/done"
coolbox alone bar "pid:$WORK/barpid" "wait:$WORK/done"
waits shows "^bar [0-9]* waiting 0 pick 1 |devel/git,"
echo enter >&3
waits test -s "$WORK/barpid"
coolbox unpicked "send:ASK branch\ndevel\n1 3\nfor $(cat "$WORK/barpid")" recv
waits shows "^ask [0-9]* branch coolbox 1/3 devel||"
check "one of a bar borealis did not start waits" \
	shows "^notices 1 focus 0$"
echo attend >&3
echo escape >&3
waits is "$WORK/unpicked" "$(printf 'NO\n')"
touch "$WORK/done"
waits test -s "$WORK/alone"

coolbox note "send:NOTE\nthe last copy of devel is 34 days old" recv
check "a notice of coolbox" \
	waits shows "^notice [0-9]* note [0-9]* [a-z]* coolbox|the last copy of devel is 34 days old|$"
check "and flare hangs up" waits is "$WORK/note" EOF

exec 3>&-
wait $flare 2>/dev/null
grep -v "^$" "$WORK/err" | sed 's/^/# /'
rm -rf "$WORK"
printf '# %d passed, %d failed\n' "$pass" "$fail"
[ "$fail" -eq 0 ]

