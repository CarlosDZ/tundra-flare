# tundra-flare

The alerts and notifications of Tundra OS (ADR-037): those of the daemons, from
their sockets, and those of programs, over D-Bus. borealis starts it and lets
it alone draw above everything; it never takes the keyboard by itself, and
Super + A attends the next one.

## Usage

```
tundra-flare
tundra-flare --version
```

## Exit status

`0` on success, `1` when it cannot run and `2` on invalid usage.

## Tests

`make check-unit` builds and runs the unit tests with ASan and UBSan.
`make check` adds the tests of the built program.

