# tundra-flare

The alerts and notifications of Tundra OS (ADR-037): those of the daemons, from
their sockets, and those of programs, over D-Bus; the window that asks for
credentials (ADR-061), for `tundra-askpass`; and the bar and the cards of
tundra-coolbox (ADR-062). borealis starts it and lets it alone draw above
everything; it never takes the keyboard by itself. Where the notices go is up
to borealis: under its header, their right edge with the header's, on the
screen that has the focus.

## Usage

```
tundra-flare
tundra-flare --version
tundra-askpass prompt
tundra-askpass --version
```

borealis starts it when the session starts and again if it dies. It reads the
alerts of tundra-networkd from `/run/tundra/network.socket` and serves
`org.freedesktop.Notifications` on the session bus.

| Key | Does |
|-----|------|
| Super + A | Closes the first notice if it only informs, or takes the keyboard to it if it has options |
| 1 to 9 | Answers that option |
| Esc | Goes back without answering |

A click on an option answers it too. Urgent notices go first, by weight and
then by arrival; the rest by arrival. Alerts of the daemons are urgent, and
their level of 1 to 10 spreads over the weights of their origin and picks a
color of its list: with `warn alert`, `warn` up to 5. A notice of D-Bus with
urgency critical is urgent, with the weight `critical`; programs of Tundra ask
for a weight with the hint `x-tundra-weight` and a color with `x-tundra-color`.
A critical one may ask for less than `critical`, never for more: it stays
urgent, after the alerts of the daemons.

## Credentials

`tundra-askpass` is what `sudo -A` and ssh run to ask for a password
(`SUDO_ASKPASS`, `SSH_ASKPASS`). It does not draw: it asks flare on
`/run/user/<uid>/tundra-flare.socket`, writes what comes back and ends. flare
listens there for its user alone, and shows a card of credentials before every
notice. What the card asks is told by the chain of processes the kernel shows
above `tundra-askpass`, not by what the program says:

| Who runs tundra-askpass | The card |
|-------------------------|----------|
| sudo | Confirm as root, or as the user of `-u`; its command, and the program that ran sudo |
| ssh | The passphrase of the key it names, the password of an account, the PIN of a security key, or a new server with its fingerprint and the options yes and no; its command, and the program that ran ssh |
| Any other | What it says it asks, declared by that program |

What the card shows of a program, its name, its order and what it says it
asks, goes through tundra-libsafetext: a control character comes as `\x1B`, an
invisible one as `\u{200B}`. When something there looks like what it is not,
such as letters of two scripts, the card is drawn in `warn` and says so on its
first line: `marked: mixed`.

The card of sudo, and of a key or an account of ssh, says which attempt it is:
`attempt 2 of 3`; that of a new server, its fingerprint whole. With
`SSH_ASKPASS_PROMPT=confirm` it has the options yes and no; with `none`, it
only informs. It hides over the lock.

When it comes out, the card takes the keyboard if the window with the focus,
told by borealis, is in that chain of processes: the shell or the frost where
sudo or git was run. Otherwise it waits for Super + A, like a notice with
options. Its field has a dot for each character typed, and then:

| Key | Does |
|-----|------|
| Enter | Gives what was typed |
| Backspace | Takes back the last character |
| Ctrl + R | Shows what was typed while it is held |
| Esc | Cancels: sudo or ssh fail as with a no |

What is typed is kept in one buffer of flare and one of `tundra-askpass`, and
wiped as soon as it is given.

## coolbox

flare knows tundra-coolbox by its program, `/usr/bin/coolbox`, on the same
socket, one card for each connection. Its cards say coolbox, the branch and who
it asks for:

| coolbox sends | The card | flare answers |
|---------------|----------|---------------|
| `ASK branch\n<branch>\n<attempt> <of>` | The password of the branch, and its attempt | `OK\n<secret>`, or `NO\n` with Esc |
| `ASK pin\n<branch>\n<attempt> <of>` | Its PIN, in a field of digits | The same |
| `ASK previous\n<branch>\n<attempt> <of>` | The password it had before the login password changed | The same |
| `ASK recovery\n<branch>` | Its recovery code, in a field of words: small letters, one space between them | The same |
| `ASK usb\n<branch>` | To mount its USB, with no field; it goes when coolbox sends `DONE\n` | `NO\n` with Esc |
| `BAR\n` | The bar | Below |
| `NOTE\n<text>` | A notice | None; flare hangs up |

An `ASK` of coolbox may end in a line `for <pid>`: the process it asks for, such
as the ssh that wants a signature. flare reads the chain of that process itself,
and the card takes the keyboard if the chain reaches the window with the focus,
or if it is a `coolbox bar` started by borealis whose bar was picked less than
5 s ago. Otherwise, with no `for`, or with a pid that is not of a process of
the user, the card waits for Super + A.

Super + P starts `coolbox bar`, which asks flare for the bar: a card with a
field and up to 8 names, which takes the keyboard as it comes out, unless the
session is locked or another card has it. When it opens, and at each change of
the field, flare sends `QUERY\n<text>`; coolbox answers with the names that
match, `LIST\n<name>\n…`, in order. flare never gets a secret from the bar.

| Key | Does |
|-----|------|
| Up, Down, Ctrl + P, Ctrl + N | Choose a name |
| Enter | `PICK <n> type\n`: coolbox types its secret in the window that had the focus |
| Tab | `PICK <n> copy\n`: coolbox copies it |
| Esc | `NO\n` |

`<n>` counts from 1. A click on a name types it too. Enter or Tab while a
list is on its way wait for it, and pick its first name; a list nobody asked
for closes the bar with `NO\n`. The names go through tundra-libsafetext: one
with a mark, or that looks like another of the list, is drawn in `warn`.

A notice of coolbox, such as the reminder of an old copy, is one of D-Bus of
normal weight, under the `program` block of `/usr/bin/coolbox`, with its title
`coolbox` and its lines through tundra-libsafetext.

## Look

Each notice is a card of 20 lines of the header of borealis wide, under the
header, its edge 8 pixels from the side of the screen; at most five are seen,
and a strip under them says how many more wait (`+4`). borealis draws its
border with the wheel of the windows, brighter while it has the keyboard; flare
tells it where each card is with `tundra_flare_v1`, and is told the line of the
header. Inside, a stripe in the color of the notice, with the level of an alert
on top and emptying from the top as its life runs out; the title in `ui.bold`,
up to three lines of body in `ui`, and the answers as buttons of pixel art with
their number, lit while it has the keyboard and dim over the lock. A red notice
(`alert`) is filled with that red and written in black, and its border blinks
while it waits. Notices slide in and out on the right in 150 ms, and the others
slide to their places.

The answers that tundra-networkd may offer, `force`, `disconnect` and `ack`,
are drawings of the toa format in
`/usr/share/tundra/flare/art/answers.toa`, one animation named as each answer;
one of the same name in `~/.config/tundra/flare/art` goes instead. Those of
D-Bus are a frame with their label in `ui`. The digits are the `font.toa` of
borealis. The drawings that come with flare are for development: the word.
The text is in the `ui` and `ui.bold` fonts of libdraw; without them flare says
so once and draws its notices without text. A card that asks for credentials is
never shown without saying what for: tundra-askpass is answered as cancelled,
so sudo or ssh fail as with a no, and flare says who asked.

## Policy

`/etc/tundra/flare`, of root, says what each origin may do: `dbus`, `networkd`,
`blueice`, and `program` blocks with the `exe` of a program of D-Bus, found by
`/proc/PID/exe` of the sender. A program stays within `dbus`.

```
dbus {
	colors = accent warn
	life = 10
	weight = 0 100
	locked = hide
}

program {
	exe = /usr/bin/tundra-howl
	colors = accent
}
```

| Key | What |
|-----|------|
| `pass` | `yes` or `no` |
| `colors`, `fallback` | Colors of the theme it may use, and the one given otherwise |
| `life` | Seconds shown, or `attended` |
| `options` | Whether it may offer options |
| `weight`, `critical` | Its range of weights, and that of a critical notice |
| `locked` | `show` or `hide` while the session is locked; none is answered over the lock |

A notice hidden by the lock starts its life when it shows. A wrong policy is
reported and the defaults are used.

## Confinement

`2755 root:network`, so that only it opens the socket of tundra-networkd. It
runs only if the other end of its inherited `WAYLAND_SOCKET` is the
`/usr/bin/tundra-borealis` that tundra-icegate started for the session. Once
started, seccomp kills it on running a program, tracing another, mounting and
the like, and refuses any socket but `AF_UNIX` and executable memory.
`tundra-askpass` is a plain program of the user.

## Exit status

`0` on success, `1` when it cannot run or its compositor is refused, and `2` on
invalid usage. `tundra-askpass` ends with `0` when it writes the answer, `1`
when it is cancelled or flare does not answer, and `2` on invalid usage.

## Tests

`make check-unit` builds and runs the unit tests with ASan and UBSan.
`make check` adds the program with a fake tundra-networkd and a D-Bus of its
own; `tundra-askpass` by hand and from ssh, against a `sshd -i` of the test; a
fake coolbox, with its bar, its cards and its notice;
with a test build of tundra-borealis next to it, the notices drawn and the
compositors refused; and with one of tundra-sudo, `sudo -A`, as root.

