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

`2755 root:network`, so that only it opens the socket of tundra-networkd. Once
started, seccomp kills it on running a program, tracing another, mounting and
the like, and refuses any socket but `AF_UNIX` and executable memory.

## Exit status

`0` on success, `1` when it cannot run and `2` on invalid usage.

## Tests

`make check-unit` builds and runs the unit tests with ASan and UBSan.
`make check` adds the program with a fake tundra-networkd and a D-Bus of its
own, and, with a test build of tundra-borealis next to it, the notices drawn.

