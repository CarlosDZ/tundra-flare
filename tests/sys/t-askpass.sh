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

WORK=$(mktemp -d /tmp/flare-askpass.XXXXXX)
mkdir -m 700 "$WORK/run"
mkdir "$WORK/bin"
ASK=$(readlink -f "$B/build/test/tundra-askpass")
SOCK=$WORK/run/tundra-flare.socket
export FLARE_ASKPASS=$SOCK FLARE_ASKPASS_EXE=$ASK FLARE_HEADLESS=1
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
hides() {
	! last | grep -q "$1"
}
is() {
	[ "$(cat "$1" 2>/dev/null)" = "$2" ]
}
from() {
	ln -sf /bin/sh "$WORK/bin/$1"
	name=$1
	shift
	"$WORK/bin/$name" -c "$*" 2>>"$WORK/from.err" &
}

check "flare listens for tundra-askpass" waits test -S "$SOCK"
check "on a socket of its user alone" \
	test "$(stat -c %a "$SOCK")" = 600

from vault "'$ASK' 'the key of my store' >'$WORK/got'; echo \$? >'$WORK/rc'"
check "tundra-askpass run by hand shows what it asks" \
	waits shows "^ask [0-9]* declared vault 0/0 the key of my store||.*|field 0$"
check "and waits for Super + A" waits shows "^notices 1 focus 0$"
echo attend >&3
waits shows "^notices 1 focus [1-9]"
echo "type s3cr" >&3
echo "type et!" >&3
echo erase >&3
echo enter >&3
check "what is typed reaches who ran it" waits is "$WORK/got" "s3cret"
check "which ends well" is "$WORK/rc" 0
check "and the card goes" waits shows "^notices 0 focus 0$"

echo "window $$" >&3
from vault "'$ASK' 'the key of my store' >'$WORK/got'; echo \$? >'$WORK/rc'"
check "with the window that ran it in the focus, it takes the keyboard" \
	waits shows "^notices 1 focus [1-9]"
echo "type abc" >&3
echo reveal >&3
check "Ctrl+R shows what is typed" waits shows "|field 3 shown$"
echo hide >&3
check "and dots again when it is let go" waits shows "|field 3$"
echo enter >&3
check "Enter gives it" waits is "$WORK/got" abc
echo "window 1" >&3
from vault "'$ASK' 'the key of my store' >'$WORK/got'; echo \$? >'$WORK/rc'"
waits shows "^ask "
check "with another window in the focus, it waits for Super + A" \
	waits shows "^notices 1 focus 0$"
echo attend >&3
echo escape >&3
waits shows "^notices 0 focus 0$"
echo "window 0" >&3

from vault "'$ASK' \"\$(printf 'the key\\033[2J')\" >/dev/null"
check "a control character in what it asks comes escaped" \
	waits shows 'declared vault 0/0 the key\\x1B\[2J|'
echo attend >&3
echo escape >&3
waits shows "^notices 0 focus 0$"

from vault "'$ASK' 'the key of my store' >'$WORK/got'; echo \$? >'$WORK/rc'"
waits shows "^ask "
echo attend >&3
echo "type no" >&3
echo escape >&3
check "Esc cancels" waits is "$WORK/rc" 1
check "with nothing written" test ! -s "$WORK/got"

from vault "SSH_ASKPASS_PROMPT=confirm '$ASK' 'Allow?' >'$WORK/got'; echo \$? >'$WORK/rc'"
check "a confirmation has its options" \
	waits shows "^ask [0-9]* declared vault 0/0 Allow?||.*|yes,no$"
echo attend >&3
echo "answer 1" >&3
check "and 1 says yes" waits is "$WORK/got" yes

from vault "'$ASK' 'the key of my store' >'$WORK/got'; echo \$? >'$WORK/rc'"
waits shows "^ask "
pkill -f -x "$ASK the key of my store"
check "a tundra-askpass that is killed takes its card" \
	waits shows "^notices 0 focus 0$"

FLARE_ASKPASS=$WORK/none "$ASK" "x" >"$WORK/got" 2>"$WORK/lone"
check "with no flare, tundra-askpass fails" test "$?" = 1
check "and says so" grep -q "connect error" "$WORK/lone"
"$ASK" >/dev/null 2>&1
check "and it needs what it asks" test "$?" = 2

SSHD=$(command -v sshd || echo /usr/sbin/sshd)
if [ -x "$SSHD" ] && command -v ssh-keygen >/dev/null && command -v setsid >/dev/null; then
	ssh-keygen -q -t ed25519 -N tundra -C flare -f "$WORK/id"
	ssh-keygen -q -t ed25519 -N "" -C flare -f "$WORK/host"
	cp "$WORK/id.pub" "$WORK/authorized_keys"
	cat >"$WORK/sshd_config" <<EOC
HostKey $WORK/host
AuthorizedKeysFile $WORK/authorized_keys
StrictModes no
UsePAM no
PasswordAuthentication no
KbdInteractiveAuthentication no
PubkeyAuthentication yes
PidFile none
EOC
	push() {
		from git "setsid -w env WAYLAND_DISPLAY=flare-test SSH_ASKPASS='$ASK' \
ssh -F /dev/null -o 'ProxyCommand=$SSHD -i -f $WORK/sshd_config' \
-o UserKnownHostsFile=$WORK/known_hosts -o GlobalKnownHostsFile=/dev/null \
-o StrictHostKeyChecking=ask -o CheckHostIP=no -o IdentityFile=$WORK/id \
-o IdentitiesOnly=yes -o IdentityAgent=none localhost echo pushed \
</dev/null >'$WORK/ssh.out' 2>'$WORK/ssh.err'; echo \$? >'$WORK/ssh.rc'"
	}
	push
	check "ssh with no terminal shows a new server, for git" \
		waits shows "^ask [0-9]* host git 0/0 localhost (.*)|ED25519 SHA256:.*|ssh -F /dev/null .*|yes,no$"
	echo attend >&3
	echo "answer 1" >&3
	check "then the key it names" \
		waits shows "^ask [0-9]* key git 1/3 $WORK/id||ssh .*|field 0$"
	echo attend >&3
	echo "type wrong" >&3
	echo enter >&3
	check "a wrong passphrase is the second attempt" \
		waits shows "^ask [0-9]* key git 2/3 $WORK/id|"
	echo attend >&3
	echo "type tundra" >&3
	echo enter >&3
	check "and the right one opens the key" waits is "$WORK/ssh.rc" 0
	check "for ssh to run its command" is "$WORK/ssh.out" pushed
	check "and the new server is known" grep -q localhost "$WORK/known_hosts"
	rm -f "$WORK/ssh.rc"
	push
	check "a known server only asks for the key" \
		waits shows "^ask [0-9]* key git 1/3 $WORK/id|"
	echo attend >&3
	echo escape >&3
	check "and Esc makes ssh fail as a no" waits is "$WORK/ssh.rc" 255
else
	echo "# no sshd, ssh-keygen or setsid; ssh skipped"
fi

rm -f "$WORK/rc"
fields=$(grep -c '|field' "$WORK/out")
echo "textless 1" >&3
from sudo "'$ASK' '[sudo] password for me: ' >/dev/null && true; \
echo \$? >'$WORK/rc'"
check "without text, what sudo -A asks fails as a no" waits is "$WORK/rc" 1
check "with no card with a field drawn" \
	[ "$(grep -c '|field' "$WORK/out")" = "$fields" ]
check "and flare says who asked" \
	grep -q "no text to show what sudo asks, cancelled" "$WORK/err"
rm -f "$WORK/rc"
from "$(printf 'su\033[2Jdo')" "'$ASK' 'x' >/dev/null; echo \$? >'$WORK/rc'"
waits is "$WORK/rc" 1
check "in its safe form, never raw" \
	grep -q 'no text to show what su\\x1B\[2Jdo asks, cancelled' "$WORK/err"
check "with no escape reaching the log" \
	[ "$(tr -cd '\033' <"$WORK/err" | wc -c)" = 0 ]
echo "textless 0" >&3

exec 3>&-
wait $flare 2>/dev/null
check "flare takes its socket away when it ends" test ! -e "$SOCK"
grep -v "^$" "$WORK/err" | sed 's/^/# /'
rm -rf "$WORK"
printf '# %d passed, %d failed\n' "$pass" "$fail"
[ "$fail" -eq 0 ]
