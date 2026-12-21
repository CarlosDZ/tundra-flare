#!/bin/sh
S=$SUDO_DEV/build/sys/sudo
if [ -z "$SUDO_DEV" ] || [ ! -x "$S" ]; then
	echo "# no test build of tundra-sudo; skipped"
	exit 0
fi
if [ "$(id -u)" -ne 0 ]; then
	exec sudo env SUDO_DEV="$SUDO_DEV" LD_LIBRARY_PATH="$LD_LIBRARY_PATH" \
		ASAN_OPTIONS="$ASAN_OPTIONS" sh "$0"
fi
U=${SUDO_USER:-}
if [ -z "$U" ] || [ "$U" = root ]; then
	echo "# not started by a user through sudo; skipped"
	exit 0
fi
case $(findmnt -no OPTIONS -T /var/tmp) in
*nosuid*)
	echo "# /var/tmp is mounted nosuid; skipped"
	exit 0
	;;
esac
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

uid=$(id -u "$U")
gid=$(id -g "$U")
R=/var/tmp/tundra-sudo-test
PAM=/etc/pam.d/tundra-sudo-test
WORK=$(mktemp -d /tmp/flare-sudo.XXXXXX)
cleanup() {
	rm -rf "$R" "$WORK"
	rm -f "$PAM"
}
trap cleanup EXIT INT TERM
rm -rf "$R"
install -d -m 755 "$R"
install -m 4755 "$S" "$R/sudo"
install -m 755 "$B/build/test/tundra-askpass" "$R/askpass"
printf '%s\n' '#!/bin/sh' '[ "$PAM_TYPE" = auth ] || exit 0' \
	'p=$(tr -d "\000")' '[ "$p" = tundra ]' >"$R/pass.sh"
chmod 755 "$R/pass.sh"
pam_exec="pam_exec.so expose_authtok quiet $R/pass.sh"
printf '%s\n' "auth [success=1 default=ignore] $pam_exec" \
	'auth requisite pam_deny.so' 'auth required pam_permit.so' \
	'account required pam_permit.so' 'session required pam_permit.so' >"$PAM"
printf '%s\n' 'Defaults use_pty' 'Defaults pam_service=tundra-sudo-test' \
	"$U ALL=(ALL:ALL) ALL" >"$R/sudoers"
chmod 440 "$R/sudoers"
: >"$R/sudo.conf"
chmod 644 "$R/sudo.conf"

chown "$uid:$gid" "$WORK"
mkdir -m 700 "$WORK/run"
chown "$uid:$gid" "$WORK/run"
ASK=$(readlink -f "$B/build/test/tundra-askpass")
SOCK=$WORK/run/tundra-flare.socket
as() {
	setpriv --reuid="$uid" --regid="$gid" --init-groups \
		env -i PATH=/usr/bin:/bin HOME="$WORK" \
		LD_LIBRARY_PATH="$LD_LIBRARY_PATH" ASAN_OPTIONS="$ASAN_OPTIONS" \
		FLARE_ASKPASS="$SOCK" FLARE_ASKPASS_EXE="$ASK" FLARE_HEADLESS=1 \
		FLARE_NETD="$WORK/network.socket" FLARE_POLICY=/dev/null \
		SUDO_ASKPASS="$ASK" "$@"
}

mkfifo "$WORK/in"
as "$B/build/test/tundra-flare" <"$WORK/in" >"$WORK/out" 2>"$WORK/err" &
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
ln -s /bin/sh "$WORK/icelink"
run() {
	rm -f "$WORK/got" "$WORK/rc"
	as "$WORK/icelink" -c "'$R/sudo' -A -k id -u >'$WORK/got' \
2>'$WORK/sudo.err'; echo \$? >'$WORK/rc'" &
}

check "flare listens for tundra-askpass" waits test -S "$SOCK"
FLARE_ASKPASS=$SOCK "$R/askpass" x >/dev/null 2>"$WORK/root"
check "root is refused by flare" test "$?" = 1
check "for being another user" grep -q "a client of uid 0 refused" "$WORK/err"
setpriv --reuid=65534 --regid=65534 --clear-groups \
	env FLARE_ASKPASS="$SOCK" "$R/askpass" x >/dev/null 2>"$WORK/other"
check "another user does not even reach the socket" \
	grep -q "connect error" "$WORK/other"

run
check "sudo -A asks flare to confirm as root, for who ran sudo" \
	waits shows "^ask [0-9]* root icelink 1/3 root||id -u|field 0$"
echo attend >&3
echo "type tundra" >&3
echo enter >&3
check "the right password reaches sudo" waits is "$WORK/rc" 0
check "which runs its command as root" is "$WORK/got" 0

run
waits shows "^ask [0-9]* root icelink 1/3"
echo attend >&3
echo "type wrong" >&3
echo enter >&3
check "a wrong one is the second attempt" \
	waits shows "^ask [0-9]* root icelink 2/3 root||id -u|field 0$"
echo attend >&3
echo escape >&3
check "and Esc makes sudo fail as a no" waits is "$WORK/rc" 1
check "without running its command" test ! -s "$WORK/got"

run
waits shows "^ask [0-9]* root icelink 1/3"
echo attend >&3
echo escape >&3
check "Esc at the first attempt too" waits is "$WORK/rc" 1

exec 3>&-
wait $flare 2>/dev/null
grep -v "^$\|uid 0 refused\|org.freedesktop" "$WORK/err" | sed 's/^/# /'
printf '# %d passed, %d failed\n' "$pass" "$fail"
[ "$fail" -eq 0 ]
