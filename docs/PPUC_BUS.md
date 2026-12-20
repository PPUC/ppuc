# ppuc-bus

`ppuc-bus` talks to the IO boards on the bus without a game: it scans the
addresses, reads the boards' counters and diagnostics, updates their firmware,
and, given a game folder, tries out switches, coils, lamps and LEDs (the
bench). It is the bus access of the config tool (`config-tool-qt`, Run →
Boards), and a tool of its own at the cabinet. `build.sh` packages it beside
`ppuc-pinmame`.

It links libppuc: the bus alone through `PPUC::OpenBus()` and the per-address
admin queries, the bench through `PPUC::Connect()` like ppuc-pinmame. The
firmware rules are `src/FirmwarePolicy.*`, the same code ppuc-pinmame's update
at startup runs, so both always agree on what may be written to a board.

## By hand

```sh
ppuc-bus -s /dev/ttyUSB0 scan
ppuc-bus -s /dev/ttyUSB0 stats --board 1
ppuc-bus -s /dev/ttyUSB0 diagnostics
ppuc-bus -s /dev/ttyUSB0 plan
ppuc-bus -s /dev/ttyUSB0 update --board 1 --firmware-path /path/to/firmware
ppuc-bus -s /dev/ttyUSB0 update --board 1 --image IO_16_8_1-0.5.12.uf2 --allow-firmware-downgrade
```

Without `--firmware-path` or `--image`, `plan` and `update` take the images in
the `firmware` folder beside `ppuc-bus`, which a build and the AppImage put
there; ppuc-pinmame does the same with the folder beside it. A JSON command
without `firmwarePath` or `image` does too.

`-s sim:<socket>` reaches io-boards' board simulator. The exit status is 1
when the command failed (an update refused or broken off, the port not open).

## Update rules

For each board that answered, with the image for its type (the newest in the
folder, or the one chosen file):

| Decision | Meaning | Allowed with |
|---|---|---|
| `update` | the image will be written | - |
| `noAnswer` | the board did not report a version: flash it over USB | never |
| `noImage` | no image for its type | - |
| `otherType` | the chosen image is for another board type | never |
| `upToDate` | the same version, no build that differs | - |
| `otherBuild` | the same version, another build id | `allowDev` / `--allow-dev-firmware-update` |
| `boardNewer` | the board runs a newer version | `allowDowngrade` / `--allow-firmware-downgrade` |
| `notValidated` | the board type never ran on hardware | `allowUnvalidated` / `--allow-unvalidated-firmware-update` |

A chosen file must be named `<board type>-<x.y.z>[+<build id>].uf2`; the name
says which board it may go to, and a file whose name does not parse is
refused. The UF2 must be for an RP2040. The board's version is asked again
right before the transfer. After the transfer the board answers for three
seconds more, then reboots and copies the image; `ppuc-bus` waits up to 60 s
for it to come back and reports its version and why it started.

## The bench

`bench` loads `<gameFolder>/io-boards.yaml`, checks each board's type against
the configuration, configures the boards and starts the run loop, and switches
the game-on relay on (as ppuc-pinmame's coil test does). The boards' own gate
(coin door, high power) still decides whether a coil moves.

- A coil is only pulsed: for its `maxPulseTime`, or less when asked, never
  more than 100 ms; 30 ms for a coil without `maxPulseTime`. The board cuts it
  again by its own `maxPulseTime`.
- One coil at a time, and 500 ms between two pulses of one coil.
- The game-on relay cannot be pulsed.
- Everything off on `allOff`, `close`, when stdin closes and on exit.

## JSON lines (`--json`)

One command per line on stdin, one event per line on stdout; libppuc's log goes
to stderr. Every event a command causes carries its `id`; a command ends with
`{"ev":"done","id":…,"cmd":…}` or `{"ev":"error","id":…,"message":…}`. On start:
`{"ev":"ready","version":…,"libppuc":…,"port":…}`, or an error and exit 1 when
the port cannot be opened.

| Command | Events |
|---|---|
| `{"cmd":"scan"}` | `board` per address 0-7: `responded`, `type`, `firmware`, `buildId`, `capabilities`, `adminProtocol`, `validated` |
| `{"cmd":"stats","board":n?}` | `stats`: counters, `powerOn`, `coinDoorClosed`, `resetCause`, `lastStart` |
| `{"cmd":"diagnostics","board":n?}` | `diagnostics`: `fields`, the board's named counters |
| `{"cmd":"plan","firmwarePath"\|"image":…, "allowDowngrade","allowDev","allowUnvalidated"}` | `plan` per board: `decision`, `from`, `to`, `image` |
| `{"cmd":"update","board":n, …as plan}` | `plan`, `progress` (`sent`, `total`), `updated` (`ok`, `error`), `back` (`firmware`, `lastStart`) |
| `{"cmd":"bench","gameFolder":…}` | `bench`: `coils`, `switches` (with `closed`), `lamps`, `maxPulseMs`; then `switch` (`number`, `closed`) on every change |
| `{"cmd":"coil","number":n,"pulseMs":ms?}` | `coil` (`pulseMs`, `limited`), later `coilOff` |
| `{"cmd":"lamp","number":n,"on":b}` | - |
| `{"cmd":"lampColor","number":n,"rgb":"rrggbb"?}` | - (no `rgb`: the configured colour) |
| `{"cmd":"gi","string":n,"level":0-8?,"rgb":"rrggbb"?}` | - |
| `{"cmd":"allOff"}`, `{"cmd":"close"}`, `{"cmd":"quit"}` | - |

stats/diagnostics without `board` ask the boards the last scan found. During
the bench only `stats` (of the configured boards) and the bench commands work.

## Tests

`ppuc_tests` covers `FirmwarePolicy`; `ppuc_bus_smoke`
(`tests/integration/bus_smoke.sh`) runs scan, plan, an update and the bench's
coil limits on the board simulator.
