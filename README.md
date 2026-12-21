# tundra-flare

The alerts and notifications of Tundra OS (ADR-037): those of the daemons, from
their sockets, and those of programs, over D-Bus. borealis starts it and lets
it alone draw above everything; it never takes the keyboard by itself. Where
the notices go is up to borealis: under its header, their right edge with the
header's, on the screen that has the focus.

## Usage

```
tundra-flare
tundra-flare --version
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

## Exit status

`0` on success, `1` when it cannot run or its compositor is refused, and `2` on
invalid usage.

## Tests

`make check-unit` builds and runs the unit tests with ASan and UBSan.
`make check` adds the program with a fake tundra-networkd and a D-Bus of its
own, and, with a test build of tundra-borealis next to it, the notices drawn
and the compositors refused.

