# The PPUC Stack

Architecture, dependency model, and build system across all PPUC repositories.

This document lives in the `ppuc` repository because `ppuc` is the root of the
build graph: `platforms/<platform>/<arch>/build.sh` transitively builds every
other C++ component in the stack. Start here.

Paths are written repo-qualified — `libppuc/src/PPUC.cpp` means the file
`src/PPUC.cpp` in the `libppuc` repository.

## 1. What PPUC Is

PPUC repairs, modernizes, and extends solid-state pinball machines of the 80s
and 90s, and can drive homebrew machines. A PC or Raspberry Pi runs the original
game ROM under PinMAME and acts as the CPU, driving RP2040-based IO boards in
the cabinet over RS485.

The stack is six independent repositories:

| Repository    | Upstream                              | Stack | Version | Role |
|---------------|---------------------------------------|-------|---------|------|
| `ppuc`        | `github.com/PPUC/ppuc`                | C++20 / CMake | 0.3.0 | CLI applications: `ppuc-pinmame`, `ppuc-menu`, `ppuc-backbox`, `ppuc-bus`; root of the build graph |
| `libppuc`     | `github.com/PPUC/libppuc`             | C++ / CMake shared lib | 0.3.0 | Host-side machine config + RS485 v2 transport |
| `io-boards`   | `github.com/PPUC/io-boards`           | C++ / PlatformIO (RP2040) | 0.2.0 | IO board firmware; owns the wire protocol |
| `libsdldmd`   | `github.com/PPUC/libsdldmd`           | C++ / CMake shared lib | 0.1.0 | SDL3 DMD/translite rendering on top of libdmdutil |
| `libvpxhost`  | `github.com/PPUC/libvpxhost`          | C++20 / CMake static lib | 0.1.0 | VPX plugin bus, shared with the ColorizingDMD editor |
| `config-tool` | `github.com/PPUC/config-tool`         | PHP / Drupal 11 / DDEV | – | Web frontend that authors game configuration + Lua rules |
| `ppuc_games`  | `github.com/mkalkbrenner/ppuc_games`  | data | – | Example/production game folders and config-tool exports |

Companion documents in this directory:

- [`PLATFORMS.md`](PLATFORMS.md) — the numbers PinMAME gives each vendor's
  system, LEDs that mix three lamps, lamp numbers above 255, and the
  design for lamp levels (SAM, SPIKE 1)
- [`PLUGIN_MIGRATION.md`](PLUGIN_MIGRATION.md) — **in progress**: moving PPUC
  onto the VPX pinball plugin bus. Replaces libpinmame with PinMAME-as-a-plugin,
  makes PPUC a CTLPI provider, and decomposes the DMD stack into plugins. Also
  carries the upstream PR set for `vpinball` / `libdmdutil` / `libzedmd`.
- [`ASSESSMENT.md`](ASSESSMENT.md) — independent architecture review, current
  state, and prioritized stabilization backlog.
- [`STABILIZATION_PLAN.md`](STABILIZATION_PLAN.md) — proposed work plan for
  tests, validators and diagnostics that does not depend on hardware
  measurement.
- [`BUS_MEASUREMENT.md`](BUS_MEASUREMENT.md) — logic-analyzer brief for
  establishing real RS485 cycle timing and what the switch-reply delay
  compensates for.
- [`RS485_HOST_ADAPTERS.md`](RS485_HOST_ADAPTERS.md) — Raspberry Pi carrier
  board versus USB-RS485 adapters, how each hands the bus over, and what
  `SwitchReplyDelayUs` to use with each.
- [`TIMINGS.md`](TIMINGS.md) — every hardcoded delay, poll rate and timeout a
  switch or coil can wait behind, and which of them are worth tuning.
- [`VIDEO_MODES.md`](VIDEO_MODES.md) — concept: small Lua games on the
  backbox screen, played with the flipper, launch and lockbar buttons, that
  score for the pinball game.
- [`V2_PROTOCOL.md`](V2_PROTOCOL.md) — reference for the V2 wire protocol:
  framing, frame types, payload layouts, session lifecycle and timing, plus a
  section recording missing features and future work.
  `io-boards/src/PPUCProtocolV2.h` is the authoritative definition.

- [`RULES_AND_EFFECTS.md`](RULES_AND_EFFECTS.md) — what Lua rules can do and the
  `ppuc.*` API.
- [`INTERCEPTOR.md`](INTERCEPTOR.md) — host-side interception of physical machine
  events before they reach PinMAME.

The authoritative CLI, game-folder and INI reference is `README.md` in the
repository root.

## 2. The Stack At A Glance

```
  config-tool (Drupal)                 ppuc_games (game folders)
        |  exports game folder / io-boards.yaml / rules.lua / ppuc.ini
        v
  ┌───────────────────────────── PC / SBC ─────────────────────────────┐
  │  ppuc-pinmame                                                      │
  │    GameEngine ── PinmameEngine (libpinmame) | ScriptEngine (EM)    │
  │    LuaRulesEngine ── game rules, interceptor, callouts             │
  │    MediaPluginHost ── VPX plugins: PUP, B2S, AltSound              │
  │    libdmdutil + libsdldmd ── DMD, AltColor/Serum, translite        │
  │    AudioOutput ── SDL3_mixer music, flite / espeak-ng speech       │
  │    libppuc ── YAML config, dense bitmap mapping, RS485 v2          │
  └───────────────────────────────┬────────────────────────────────────┘
                                  │ RS485, 250000 baud, v2 framing
                    ┌─────────────┴─────────────┬──────────────┐
                    v                           v              v
              IO board 0                  IO board 1     … up to 8
              (RP2040, dual core)
              core 0: IOBoardController + EventDispatcher (bus, switches, PWM)
              core 1: EffectsController (LED strips, PWM effects)
                    |
              coils, lamps, GI, WS2812 strips, switch matrix, dedicated switches

  ppuc-backbox (optional, separate machine) ← TCP :6789 DMD server ← ppuc-pinmame
```

### Layering rule

1. `ppuc` is the application layer: CLI, PinMAME, rules, media, presentation.
2. `libppuc` is the host protocol/config layer.
3. `io-boards` is the firmware layer and the **protocol source of truth**.

Keep features at the lowest layer that can own them, and no lower.

### How PinMAME is driven

`ppuc` does not drive PinMAME directly; it embeds **libpinmame**, which exposes
an event and delta model:

- solenoids, display, sound commands, mechs and state changes arrive as
  **callbacks** (`OnSolenoidUpdated`, `OnDisplayUpdated`, `OnSoundCommand`, …)
- lamps and GI are drained as **deltas** (`PinmameGetChangedLamps`,
  `PinmameGetChangedGIs`)
- physical switches are **pushed in** with `PinmameSetSwitch`; original-matrix
  switch numbers pass through directly, 240 to 255 map to PinMAME's 0 to -15
  (cabinet switches), 200 to 239 never reach the ROM. Every platform's numbers:
  [`PLATFORMS.md`](PLATFORMS.md)

This pairs deliberately with the wire protocol: libpinmame emits deltas,
`libppuc` folds them into a snapshot, and the snapshot goes out at constant
cost. Gameplay complexity is therefore free on the bus — multiball costs no more
bandwidth than an idle playfield.

## 3. Repository Details

### `ppuc` — applications

- `src/ppuc.cpp` (~5k lines): main entry point. CLI parsing (`cargs`), INI and
  game-folder resolution, the `GameEngineHost` fan-out, runtime loop, bench
  test modes, ball search, switch refresh, DMD/translite setup.
- `src/GameEngine.h`: the engine seam. `GameEngine` (start/stop/update/poll/
  send-switch) and the `GameEngineHost` sink that everything else hangs off.
  Depends on nothing but the standard library, which is what lets `ppuc_tests`
  link engine-facing code.
- `src/PinmameEngine.*`: `GameEngine` over libpinmame. **Being replaced** by a
  plugin-based engine — see `docs/PLUGIN_MIGRATION.md`.
- `src/ScriptEngine.*` + `src/game/`: the ROM-less engine for electro-mechanical
  machines, driven by config and Lua rules.
- `src/LuaRulesEngine.*`: embedded Lua 5.4 rules engine (`ppuc.*` namespace).
- `src/scoreboard/`: a game's own backbox screen around the scene videos
  (`scoreboard/scoreboard.yaml` in the game folder). `ScoreboardModel` is the
  SDL-free part (layout, the feed from the machine thread, text); `BurnEffect`
  makes burnt-in glyphs once at load; `Scoreboard` draws with SDL over the PUP
  backglass or in its own window; `ScoreboardPreview` → `ppuc-scoreboard-preview`.
- `src/MediaPluginHost.*`: hosts VPX message plugins (PUP, B2S, AltSound) via
  `MsgPluginManager` from the vpinball plugin SDK.
  - **A B2S's lights.** B2S binds a bulb to a lamp, solenoid or GI string
    (`RomIDType`) through the CTLPI state sources of the `pinmame::`
    controller; a bulb with a `B2SID` is a lamp bulb of that number. For a ROM
    libpinmame publishes them. For a ROM-less game (`provideController`) the
    host does, from game start to game end, as the VPX plugin does: lamps
    1-255, solenoids 1-64, GI strings 0-7 (config strings 1-8, level / 8),
    float `GetState` readers over atomics. They are fed where the game's
    outputs pass: lamps and coils from `PpucInterceptorSink` (after the rules'
    overrides), GI from the script engine's `setGi`.
  - **B2SSetData.** Only `'L'` events become `B2SSetData(id, value)`. B2S has
    one script channel, the lamp channel, so that is where a rule lights an EM
    backglass's B2SIDs (`ppuc.pupTrigger('L', id, value)`, matched against a
    bulb's `B2SValue`). `'S'` and `'G'` went there too and lit the lamp bulb of
    their number (solenoid 5 flashed lamp 5); they reach a B2S through the
    state sources only, under PinMAME as well.
- `src/AudioOutput.*`: SDL3_mixer background music and speech mixing/ducking.
- `src/SpeechService.*`, `FliteSpeechService`, `ESpeakNgSpeechService`: speech
  callouts; backends are compiled in only when staged in `third-party`.
- `src/menu.cpp` → `ppuc-menu`: SDL3 game launcher/selector.
- `src/backbox.cpp` → `ppuc-backbox`: standalone DMD/backglass client that
  connects to the `libdmdutil` DMD server exposed by `ppuc-pinmame`
  (`--backbox-address`, default port `6789`).
- `src/bus/BusTool.cpp` → `ppuc-bus`: the boards on the bus without a game
  (scan, diagnostics, firmware update by `FirmwarePolicy`, a bench), by hand
  or as JSON lines for the config tool. [`docs/PPUC_BUS.md`](PPUC_BUS.md).
- Also read: `README.md` (full CLI + game folder reference),
  `docs/RULES_AND_EFFECTS.md`, `docs/INTERCEPTOR.md`.

CMake options: `PPUC_BUILD_MENU`, `PPUC_BUILD_BACKBOX` (both `ON`),
`PPUC_USE_KMSDMD` (use `libkmsdmd` instead of SDL/`libsdldmd`, for KMS-only
Linux targets), `ENABLE_SANITIZERS`.

### `libppuc` — host library

- `src/PPUC.cpp` (~1.9k lines): YAML load + schema validation, board/device
  registration, config frame generation, derivation of dense coil/lamp/switch
  mappings, virtual-board handling, public API.
- `src/RS485Comm.cpp` (~2k lines): serial transport (`libserialport`), v2 frame
  encode/decode, output snapshot loop, token-ring switch polling, epoch session
  resync, timing tuning constants.
- `src/PPUC.h` / `src/PPUC_structs.h`: the public API consumed by `ppuc`.
- Consumes shared protocol headers copied from `io-boards` into
  `third-party/include/io-boards/`.

### `io-boards` — RP2040 firmware

- `src/main.cpp`: boot staging + built-in-LED status patterns, explicit UART mux
  (RS485 TX `GPIO0`, RX `GPIO1`, DE `GPIO2`), core split, watchdog that kills
  high-power outputs on stalled polling.
- `src/EventDispatcher/*`: v2 framing/parsing, mapping tables, switch token
  chain, bridging of v2 bitmaps into internal `Event`/`ConfigEvent` objects,
  `MultiCoreCrossLink` between cores, stats and diagnostics reports over the bus.
- `src/IOBoardController.*`: board address from the analog DIP/resistor ladder
  on GPIO 28, local device registration, config topic handling.
- `src/IODevices/*`: dedicated switches (PIO), switch matrix (PIO), PWM outputs
  including the pulse-envelope and fast-flip safety logic.
- `src/EffectDevices/*`, `src/Effects/*`, `EffectsController`: core-1 effect
  engine (WS2812FX segments, PWM waves, blink/impulse/ramp effects) with a
  priority stack keyed by `EffectDevice* + deviceStackScope()`.
- `src/PPUCProtocolV2.h`: **the** wire format definition.
- Root-level `*.ino` files are legacy and are not the active firmware.

`ppuc`'s `build.sh` builds the firmware of the pinned revision into
`ppuc/firmware`, one snapshot image per board type, when `pio` is installed. The
C++ build only consumes its protocol headers, via `libppuc`.

The same firmware also builds for macOS and Linux as the **board simulator**
(`io-boards/sim/`, [`io-boards/docs/SIMULATOR.md`](../../io-boards/docs/SIMULATOR.md)):
one process per board behind a simulated RS485 bus, which libppuc reaches as
serial port `sim:<socket>` and which reports every output, LED string and
finding over a JSON state socket. It tests the libppuc-firmware path - config
upload, protocol, pulse envelopes, fast flip, debounce, LED effects - without
hardware: io-boards CI with a host of its own, libppuc's tests through
`PPUC::Connect()`, ppuc's `ppuc_sim_smoke` with a Lua game. `build.sh` packages
it into `ppuc/sim`.

### `libsdldmd`

SDL3 renderer implementing `DMDUtil::RGB24DMD`: windowed/fullscreen DMD,
translite/backglass images, scaling modes including `xbrz`, rotation, multi
screen placement. Used by both `ppuc-pinmame` and `ppuc-backbox`.

### `libvpxhost`

The VPX plugin bus: `vpxhost::PluginBus` around vpinball's `MsgPluginManager`,
plugin discovery and loading, settings overrides (every SDK setting type), the
script class registry and the logging API. Shared with the ColorizingDMD
editor, so it holds nothing application-specific (no SDL; `ppuc` keeps its
plugin folder lookup in `src/PluginDir.cpp`). Only its source is staged
(`ppuc_stage_libvpxhost_source`); `ppuc`'s CMake builds it as a static
subproject against the same plugin SDK as everything else.

Its optional `vpxhost::media` answers the `MediaAPI` that PUP and FlexDMD ask
the host for since vpinball bc03310, on VPX's own decoder and the FFmpeg that
`external.sh` builds for the plugins (staged into PPUC's runtime libraries too,
next to the executables). `MediaPluginHost` serves it and fills
`VPXPluginAPI::UpdateTextureFromFrame`; without both, PUP crashes on its first
video. The CMake switches it on when FFmpeg is staged.

### `config-tool`

Drupal 11 site (install profile `web/profiles/custom/ppuc`, module
`web/modules/custom/ppuc_games`, theme `ppuc_claro`). Games are modelled as
node types: `game`, `i_o_board`, `switch`, `switch_matrix`,
`switch_matrix_switch`, `pwm_device`, `pwm_effect`, `addressable_led(s)`,
`led_effect`, `dip_switch`, `ppuc_settings`, `rule`.

`src/Controller/GamesController.php` (~1.3k lines) is the export engine and
generates, per game node:

| Route | Output |
|-------|--------|
| `/node/{n}/yaml` | `io-boards.yaml` for `libppuc` |
| `/node/{n}/ppuc.ini` | runtime INI |
| `/node/{n}/rule.lua` | merged Lua rules |
| `/node/{n}/rules.tar.gz` | rules + Blockly workspace |
| `/node/{n}/game-folder.tar.gz` | complete `--game` folder |
| `/node/{n}/zip`, `/node/import-zip` | full project export/import |

`boards/*.php` hold port→GPIO mappings per hardware board (`IO_16_8_1`,
`IO_16x8_matrix`, `Out_8x10`, `Opto_16`). The export names each board's `type`,
and `libppuc` checks every device against that board's pins using
`io-boards/src/PPUCBoardTypes.h`, the table the firmware uses too. Dev environment is DDEV; a prebuilt image is published to
`ghcr.io/ppuc/config-tool`. This repository is outside the `ppuc` build graph.

### `ppuc_games`

Game folders and config-tool exports (`t2`, `tmwrp`, `flash`) used as real-world
test material, and the canonical example of the `--game` folder layout.

## 4. Configuration And Data Model

One game = one **game folder**, passed as `ppuc-pinmame --game <dir>`:

```
<game>/
  io-boards.yaml        # machine hardware description, consumed by libppuc
  ppuc.ini              # runtime settings ([Game], [Runtime], DMD, translite …)
  game.yaml             # a ROM-less game's definition (emGame:, tilt:, ...);
                        #   kit: true loads PPUC's game kit (lua/kit) first,
                        #   kitAddons: [video] the add-ons in addons/<name>/
  addons/<name>/        # kit add-ons the game carries (addon.yaml, *.lua)
  rules/*.lua           # Lua rules, loaded in filename order (after the kit)
  music/*               # background music playlist
  translite-on.*        # in-game backglass image
  translite-off.*       # attract backglass image
  <rom>.directb2s       # optional B2S backglass
  pup/pupvideos/<rom>/  # optional PUP pack
  pinmame/roms|nvram|cfg|altsound|altcolor/
```

Precedence: CLI options > `ppuc.ini` > built-in defaults. Where things are is
not a setting: the package's folders above say it, and `ppuc.ini` names no
paths. The path keys of the layouts before PPUC packages (`[Paths]` ConfigFile,
Rom, Serial, PinmamePath, Rules, MusicFiles, Translite, TransliteAttract,
`[Runtime]` AltSoundFolder, PUPFolder) are reported once at start as "ignored"
and otherwise not read (`ppuc/src/ObsoleteIniKeys.h`); config-tool-qt strips
the same keys from a project. `[Game] Rom` names the ROM and `io-boards.yaml`'s
`serialPort` the serial port. `--config`, `--rom`, `--serial` and `--rules`
remain as diagnostic overrides for one run; `--pinmame-path`, `--music-files`,
`--translite`, `--translite-attract`, `--altsound-folder` and `--pup-folder`
are gone. `[Runtime] PluginDir` and `FirmwarePath` stay: they belong to the
installation on the machine, not to the game.

`io-boards.yaml` top-level sections (validated in `libppuc/src/PPUC.cpp`):
`ppucVersion`, `rom`, `serialPort`, `platform`, `debug`, `boards`,
`dipSwitches`, `switches`, `switchMatrix`, `lampMatrix`, `switchGroups`, `pwmOutput`,
`ledStripes`, `cpuLedStripes`, `coilGiMappings`, `mechs`. Lamp numbers are
PinMAME's and may be above 255; an LED may follow three lamps (`red`, `green`,
`blue`), see `docs/PLATFORMS.md`. Per-device `effects`
blocks configure board-local effects and their triggers. `cpuLedStripes`, the
strings on the PPUC/CPU itself, are planned in `docs/DMD_BOARD_LEDS.md`: libppuc
reads them, `ppuc-pinmame` does not show them yet.

`coilGiMappings` supports Williams System 11 games that drive GI strings from a
coil: when PinMAME reports the mapped coil active, `ppuc-pinmame` sets the mapped
GI string to `onBrightness`, and to `offBrightness` when it goes inactive. See
`docs/RULES_AND_EFFECTS.md`.

Optional metadata the runtime depends on: `button: true` on switches
(cabinet/flipper controls, excluded from idle detection), `ballSearch: true` on
PWM outputs, `debounce` + `debounceMode` (`standard` / `fastFlip`),
`pollEvents: true` on switch-capable boards.

> **Three-way contract.** Firmware config topics
> (`io-boards/src/EventDispatcher/Event.h`), YAML validation
> (`libppuc/src/PPUC.cpp`), and the exporter
> (`config-tool` `GamesController.php`) describe the same schema in three
> places with no shared artifact. Whenever a section, field, accepted type, or
> optional key is added anywhere, all three must be updated.

## 5. RS485 v2 Protocol (Summary)

Authoritative definition: `io-boards/src/PPUCProtocolV2.h`.

- UART on `Serial1`, baud `250000` (`ppuc::v2::kBaudRate`) since firmware
  0.4.0, 115200 before. The transceiver is an ADM3483, slew-rate-limited for
  noise immunity and capped at **250 kbps** — a permanent hardware ceiling, and
  the bus now runs at it.
- Sync `0xA5`, 5-byte header (`sync`, `typeAndFlags`, `nextBoard`, `sequence`,
  `epoch`), CCITT-16 CRC over header + payload, big-endian multibyte fields.
- Frame types: `OutputState 0x01`, `SwitchState 0x02`, `Heartbeat 0x03`,
  `Error 0x04`, `Setup 0x05`, `Mapping 0x06`, `Reset 0x07`, `Config 0x08`,
  `SwitchNoChange 0x09`, `ConfigAck 0x0A`, `Restart 0x0B`, `Trigger 0x0C`,
  `SwitchRefresh 0x0D`.
- Limits: `kMaxBoards 8`, `kMaxCoilBits 64`, `kMaxLampBits 256`,
  `kMaxSwitchBits 256`, 5 GI strings with packed 4-bit levels (`0..8`).
- Runtime is **snapshot-driven**: one full `OutputStateFrame` per cycle, no
  deltas. `kFlagDelta` is defined but unused. How long a cycle is depends on the
  pacing, see *Output frame pacing* below: by default 4 ms *after* the switch
  chain, so about 7.5 ms with five boards; with `OutputFrameFixedRate`, 4 ms.
- Addressing is by *dense bitmap index*; `MappingFrame` binds each index to the
  logical device number. Logical numbers may be sparse and high.
- Switch polling is a **token ring**: `header.nextBoard` selects the next board;
  each selected board answers once with `SwitchState` or `SwitchNoChange` and
  carries the next token; the chain ends at `kNoBoard (0xFF)`. Frames carry no
  sender ID — chain integrity relies on token order. Only boards marked
  `pollEvents: true` participate, so output-only boards cost no cycle time.
- Session control: `RestartFrame` is the normal startup/shutdown path (clears
  board config/runtime state and outputs without rebooting). `ResetFrame` is
  the explicit hard-reboot recovery path (`ppuc-pinmame --hard-reset`).
- Presence detection is via `ConfigAck`; unacknowledged boards become host-side
  **virtual boards** whose switches the host synthesizes into the chain.

### Board-owned pulse envelopes

`PwmDevices::update()` applies `minPulseTime` and `maxPulseTime` to **every**
activated output, not only fast-switch ones. A host "off" arriving before the
minimum is scheduled rather than executed; the maximum forces the coil off
regardless of host state. The host's output bit is a *request*; the board is the
authority on how long copper is energised.

Consequences: a hung host cannot cook a coil, and coil pulse fidelity is
decoupled from bus timing entirely. Valid thermal protection is any one of
`maxPulseTime`, hold power (`holdPower` + `holdPowerActivationTime`), or a
dual-winding coil with an EOS contact.

`maxPulseTime` bounds how long one pulse lasts, `coolDownTime` (firmware
0.5.12) how soon the next one may come: the board keeps a solenoid or motor off
that long after every activation, whatever the host asks meanwhile. A request in
that time waits for its end. It is per output, in the configuration, because a
coil the ROM or the rules fire again and again (Road Show's eyes) must not
depend on the ROM's own heat counter or on Lua. For a sling or a jet it is the
re-fire lockout too: a kick rattles the leaf shut, and without a value the board
falls back to 100 ms. The config tool proposes 100 ms and warns without one, and
so does libppuc; a lower value such as 80 ms is taken.

A flasher bulb on a PWM output is bounded by its `maxPulseTime` too, and
without one the board cuts it after 1000 ms (firmware 0.5.12). The shaker is
not: the effects engine drives it from its effects only. Deferred, see
`STABILIZATION_PLAN.md` 4.10.

## 6. Cross-Repo Change Guide

Two schema checks live in `ppuc/tools/` rather than in the repository whose
schema they cover, because they compare things that live in different
repositories and `ppuc` is the only layer that legitimately knows about all of
them:

- `check-pins.sh` — the SHA pin chain. A change spanning several repositories
  cannot have its pins on `main` yet, so a branch of the same name in each
  affected repository is accepted and reported; on `main` or a tag the check
  runs with `--branch ''` and demands merged commits.
- `check-gamecore-drift.py` — ppuc's `emGame`/`tilt`/`ballSave` parser against
  config-tool-qt's fields (the Drupal config-tool's exporter until 2026-12).

`libppuc/tools/check-schema-drift.py` still owns the hardware schema, but is run
from ppuc CI against libppuc at the pinned revision. libppuc's own CI is
self-contained and clones nothing: a layer below ppuc has no business fetching
game exports or the exporter.

| Change | Repos to touch |
|--------|----------------|
| CLI option, INI key, media/presentation, rules API | `ppuc` (+ `config-tool` if it should be exported) |
| YAML schema, board/device config, mapping semantics | `libppuc` + `config-tool`, usually `io-boards` |
| Frame layout, CRC, endianness, token ring, timing | `io-boards` + `libppuc` together |
| New board-local hardware capability or config topic | `io-boards` → `libppuc` config generation → `config-tool` UI/export → optional `ppuc` exposure |
| New Lua API function | `ppuc` (`LuaRulesEngine`) + `config-tool` Blockly blocks + docs |
| DMD rendering | `libsdldmd`, possibly `libdmdutil` upstream |

When in doubt, trace one feature end to end: config-tool export → `ppuc` CLI/INI
→ `libppuc` config + transport → firmware consumption → hardware behavior.

Never treat `ppuc/external/**`, `*/third-party/**`, `ppuc/ppuc/**`,
`config-tool/vendor/**`, or `io-boards/.pio/**` as source. They are build
artifacts and `external.sh` wipes them.

## 7. Dependencies And Version Pinning

### PPUC-owned or PPUC-forked

| Dependency | Source | Used by |
|------------|--------|---------|
| `pinmame` | `mkalkbrenner/pinmame` fork | `ppuc` (libpinmame) |
| `vpinball` | `PPUC/vpinball` fork | `ppuc` (MsgPlugin SDK, PUP/B2S/AltSound plugins) |
| `libdmdutil` | `PPUC/libdmdutil` fork | `libsdldmd` |
| `libserum`, `libzedmd`, `libvni`, `libpupdmd`, `libframeutil` | vpinball org | via `libdmdutil` |
| `Adafruit_NeoPixel` | `PPUC/Adafruit_NeoPixel` fork | firmware |
| `WS2812FX` | `PPUC/WS2812FX` fork | firmware |
| `WavePWM` | `mkalkbrenner/WavePWM` | firmware |

### Third-party

`SDL3`, `SDL3_image`, `SDL3_mixer`, `libserialport` (sigrok), `yaml-cpp`,
`Lua 5.4`, `cargs`, `sockpp`, `flite`, `espeak-ng`, `libaltsound`, `FFmpeg`,
`pinmame-nvram-maps` (tomlogic), `Bounce2`, `RPI_PICO_TimerInterrupt`,
`platform-raspberrypi` (maxgerhardt) + Earle Philhower Arduino core.

### The pin chain

Every dependency is pinned by SHA or tag in a `platforms/config.sh` per repo:

- `ppuc/platforms/config.sh`: `PINMAME_SHA`, `VPINBALL_SHA` (+ its SDL/SDL_ttf/
  libaltsound/ffmpeg SHAs), `LIBPPUC_SHA`, `LIBSDLDMD_SHA`, `LIBVPXHOST_SHA`,
  `SDL_IMAGE_SHA`,
  `SDL_MIXER_SHA`, `FLITE_SHA`, `ESPEAK_NG_SHA`, `LUA_VERSION`,
  `PINMAME_NVRAM_MAPS_SHA`
- `libppuc/platforms/config.sh`: `IO_BOARDS_SHA`, `LIBSERIALPORT_SHA`,
  `YAML_CPP_SHA`
- `libsdldmd/platforms/config.sh`: `SDL_SHA`, `LIBDMDUTIL_SHA`

**These pins are the real inter-repo version contract**, and they are
*transitive*: `ppuc` pins `libppuc`, which pins `io-boards`; `ppuc` pins
`libsdldmd`, which pins `libdmdutil`, which pins its own dependencies.

> A single git tag on `ppuc` therefore closes over the entire dependency tree.
> One tag reproduces every version in the stack — no manifest to maintain.

The corollary: a change in `io-boards` only reaches a normal `ppuc` build after
`IO_BOARDS_SHA` is bumped in `libppuc` **and** `LIBPPUC_SHA` is bumped in
`ppuc`. Always check whether a task requires a pin bump.

Run `tools/check-pins.sh` to resolve and verify the chain.

## 8. Build System

### Model

`ppuc/platforms/<platform>/<arch>/build.sh` is the central entry point. It
transitively builds the entire C++ stack: libsdldmd → libdmdutil → libzedmd /
libserum / libvni / libpupdmd, plus SDL3, SDL3_image, SDL3_mixer, flite,
espeak-ng, Lua, pinmame, libppuc → libserialport / yaml-cpp, and the vpinball
media plugins.

Only two components sit outside that graph: the **io-boards firmware**
(`pio run`) and **config-tool** (`ddev`).

Every C++ repo follows the same two-step pattern:

1. `platforms/<platform>/<arch>/external.sh` — download/build/stage all
   dependencies into `third-party/include`, `third-party/build-libs/...`,
   `third-party/runtime-libs/...`, using `external/*/cache.txt` marker files
   for incremental reuse.
2. `platforms/<platform>/<arch>/build.sh` — run `external.sh`, configure CMake
   with `-DPLATFORM=... -DARCH=...`, build, then package.

Platforms: `macos/{arm64,x64}`, `linux/{x64,aarch64}`, `win/{x64,x86}` (MSVC),
`win-mingw/x64`. `libsdldmd` additionally has ios/tvos/android scripts.

CMake feature detection is *staging-driven*: flite, espeak-ng, SDL3_mixer and
KMSDMD support are enabled only if their artifacts are present in
`third-party`. Partial staging silently produces a reduced-feature binary with
only a CMake warning — check the configure log when a feature seems "missing at
runtime".

`build.sh` packages into `ppuc/ppuc/`: the three executables, all runtime
libraries, `pinmame-nvram-maps`, the VPX media plugins into `ppuc/plugins/`, and
`LICENSE` with `THIRD-PARTY-NOTICES.md`, which lists the license of every
component a package contains.
`ppuc/build/` holds the raw CMake output. Binaries link against
`@rpath`/`$ORIGIN`, so they only run next to their staged runtime libraries.

### Getting a complete build

```shell
git clone https://github.com/PPUC/ppuc.git
cd ppuc
PPUC_DEPENDENCY_SOURCE=github platforms/linux/x64/build.sh
```

That is the whole onboarding path. Substitute your platform/arch directory.

### Per-repo commands

```shell
# ppuc, incremental C++ only (deps already staged)
cmake --build build

# libppuc standalone
platforms/macos/arm64/external.sh
cmake -DPLATFORM=macos -DARCH=arm64 -DCMAKE_BUILD_TYPE=Release -B build
cmake --build build

# io-boards firmware
pio run                       # default env IO_16_8_1
pio run -e Out_8x10           # or IO_16x8_matrix, Opto_16
pio test -e native            # host-side tests
pio run --target upload

# config-tool
ddev start
ddev drush deploy
```

Useful environment variables: `BUILD_TYPE=Debug`, `PPUC_VERBOSE=1`,
`PPUC_BUILD_VPINBALL_MEDIA_PLUGINS=0` (skip the expensive vpinball/FFmpeg plugin
build), `MACOSX_DEPLOYMENT_TARGET`.

### CI

- `ppuc/.github/workflows/ppuc.yml` — matrix build (win-mingw x64, macOS arm64,
  linux x64 and aarch64), VPX's plugin alone for win x64 and x86 with MSVC, patches the git SHA into `src/ppuc_version.h`, produces release
  artifacts. macOS x64 is commented out. Linux builds on Ubuntu 22.04
  (`ubuntu-22.04`, `ubuntu-22.04-arm`) with GCC 13 from the toolchain PPA, so
  the result needs glibc 2.35, not the 2.39 of 24.04; the dependency cache is
  keyed by runner image for that reason. aarch64 runs natively on GitHub's arm
  runners; it had been off since it ran Raspberry Pi OS under QEMU. Each Linux
  job also builds the board simulator (`PPUC_BUILD_SIMULATOR=1`) and packs the
  staged tree into an AppImage (`platforms/linux/appimage/build.sh`, multi-call
  `AppRun`, libstdc++ in `compat/`), smoke-tested by `tools/test-appimage.sh`
  on the runner and in `debian:bookworm-slim`, and attached to the release.
- `libppuc/.github/workflows/libppuc.yml`, `libsdldmd/.github/workflows/…` —
  library builds.
- `io-boards/.github/workflows/io-boards.yml` — `pio run` for every board type,
  nightly schedule, enforces that a `vX.Y.Z` git tag matches
  `FIRMWARE_VERSION_*` in `src/PPUC.h`.
- `config-tool/.github/workflows/docker_image.yml` — publishes the docker image.

Version numbers are single-sourced from headers (`ppuc/src/ppuc_version.h`,
`libppuc/src/PPUC.h`, `io-boards/src/PPUC.h`) and parsed by CMake and CI.

## 9. Local Development Across Repositories

For normal builds nothing needs to be checked out except `ppuc` — dependencies
come from pinned archives. To build against a local checkout of a dependency,
set its `*_SOURCE_DIR` variable, resolved relative to the `ppuc` repo root:

```shell
LIBPPUC_SOURCE_DIR=../libppuc platforms/macos/arm64/build.sh
LIBDMDUTIL_SOURCE_DIR=../../elsewhere/libdmdutil platforms/macos/arm64/build.sh
```

Override only the dependency actually being changed; everything else stays
pinned, which keeps the build reproducible.

`PPUC_DEPENDENCY_SOURCE` controls the default:

- `explicit` (default) — pinned archives unless an explicit `*_SOURCE_DIR` is
  set, which is then symlinked in.
- `github` / `sha` — force pinned archives, ignoring any `*_SOURCE_DIR`.
- `local` — auto-point **all** managed dependencies at siblings of the `ppuc`
  repo, overridable with `PPUC_LOCAL_SOURCE_ROOT`. This requires *all* of
  `libppuc`, `libsdldmd`, `io-boards`, `libdmdutil`, `libzedmd`, `libserum`,
  `libvni`, `libframeutil`, `vpinball` to be present; a missing directory
  aborts `external.sh` under `set -e`. Use `explicit` with targeted overrides
  unless you genuinely have the full tree checked out side by side.

## 10. Invariants Worth Preserving

Established through real-machine testing. Do not casually revert them while
working on unrelated features.

**Firmware safety**

- Pulse-envelope enforcement in `io-boards/src/IODevices/PwmDevices.*`:
  `minPulseTime` defers a host "off"; `maxPulseTime` forces the coil off; after
  a max-pulse timeout a fast-switch coil must not refire until the switch opened
  and closed again. A stuck kicker/bumper switch would otherwise burn a coil.
  A `coolDownTime` keeps a coil off for that long after every activation.
  This must stay board-local — it must hold even if the host is busy or gone.
- The watchdog in `main.cpp` shuts off high-power outputs when polling stalls.
- Explicit UART mux setup in `main.cpp` (TX `GPIO0`, RX `GPIO1`, DE `GPIO2`).
- The switch token is forwarded *before* heavier runtime fanout on core 0.
- The fallback switch-reply TX path deliberately avoids
  `HardwareSerial::flush()` and uses a bounded wire-time delay before switching
  RS485 back to RX; earlier `flush()` behavior correlated with board freezes.

**Host transport timing** (`libppuc/src/RS485Comm.*`)

Switch-chain timing affects visible lamp/GI animation quality, not only switch
diagnostics. The current known-good baseline (Time Warp attract mode ran 1h40m
without communication errors) consists of: a long-enough switch-reply receive
window, `RS485_COMM_SERIAL_READ_TIMEOUT`, stale-input flush after a missed
chain, and resync only after `RS485_COMM_SWITCH_REPLY_MISS_THRESHOLD`
consecutive misses. Treat these as *tuning parameters per cabinet*, not
protocol constants.

**Host threads** (`ppuc/src/ppuc.cpp`, `RunSwitchThread()`)

Switch and coil handling never waits for anything that draws, plays or talks to
the plugin bus. `ppuc-pinmame` runs:

- PinMAME's coil poll thread (`PluginEngine`, real-time priority 40): ROM
  solenoids to the boards.
- The switch thread (priority 35): libppuc's switch queue, tilt and ball save,
  the Lua rules' switch handlers and timers, the switch hold into the engine,
  rule-held and rule-pulsed coils and lamps, ball search, the trough watch, and
  an engine that is itself the game (`GameEngine::UpdatesOnMainThread()` false:
  the ROM-less GameCore, with its DMD canvas).
- The main thread: SDL events, the plugin bus and the media host, the
  translite, the tools and slides, the virtual DMD, NVRAM saves, the health
  log, and `PluginEngine::Update()` (lamps, GI, DMD, ball and player), which has
  to share a thread with the plugin bus that publishes its sources.

They meet only through locks held for a lookup or a push (the Lua state, the
interceptor, PlayfieldAssist, the switch hold, PinMAME's switch ledger) and
through queues (`src/ThreadHandoff.h`): a switch change goes to the main thread
for the screens, and what a rule asks of the bus, a sound file or libdmdutil is
posted to it. A new call from the switch side into the main side goes through
such a queue, not around it. The DMD used to be drawn from the one loop that
also forwarded switches, and a busy animation or a page flip held every switch
up behind it.

The coin door buttons are decided on the switch thread too (`src/CoinDoor.*`):
while the PPUC tools own them, they never reach the rules or the engine; nor do
UP and DOWN with the door open in a game without a ROM, which are PPUC's master
volume. What such a game shows about the door, high power and the volume is
`src/tools/ServiceNotice.*`, fed by whichever thread knows (the door switch on
the main thread, the game-on coil on the engine's) and read by the drawing
threads, mutex-guarded and SDL-free like the rest of `src/tools/`. Files
on the USB stick (adjustments, machine memory, the switch report under the game
folder's `state/`) are written by the main thread only; a rule's `ppuc.nvSet`
only changes memory.

A service test freezes the game for every thread at once: the main thread sets
`g_gamePaused`, pauses the engine and stops `g_gameClock` (`src/PausableClock.h`),
the one clock GameCore, the rules, PlayfieldAssist and the interceptor's blinks
read; the switch thread then holds the game's switches back and gives it only
the net changes when it goes on (`src/PausedSwitches.h`). See
[EM_GAMES.md](EM_GAMES.md#service-tests-freeze-the-game).

**Effect stack**

WS2812 strips are segmented: `WS2812FXEffect::deviceStackScope()` returns the
segment, so effect arbitration is keyed by `EffectDevice* + segment`. A
high-priority effect on one segment must never stop an effect on another segment
of the same strip. Any future device with independent subregions should override
`deviceStackScope()` rather than widening the key.

**Protocol hardening constraint**

The bus carries a full output snapshot plus a complete switch token chain every
cycle, and 250 kbps is a permanent hardware ceiling. Sequence/loss detection,
heartbeats, and error reporting must ride in existing header/status fields or in
idle time — never as extra runtime frames. Any hardening change needs a
before/after measurement of output-frame cadence and switch-reply latency on
real hardware.

**Output frame pacing** (libppuc `src/OutputPacing.h`, ppuc.ini `[Runtime]`)

| Key | Default | Meaning |
|---|---|---|
| `OutputFrameIntervalMs` | 4 | Off: the quiet time after each switch chain. On: the period. |
| `OutputFrameFixedRate` | false | On: a frame every interval, the chain inside it. |
| `OutputFrameMinGapUs` | 500 | On: the least quiet time after the chain before the host sends anything. |

- **Off** (default, every cabinet measured so far): a cycle is the interval plus
  the output frame on the wire plus the chain. Dirty Harry's five boards: 4 +
  0.9 + 2.6 ms, ~130 frames/s on a Pi; the bus ~35 % busy.
- **On**: ~250 frames/s with the same boards, the bus ~75 % busy, ≥ 0.5 ms quiet
  after each chain. A chain longer than the interval minus the gap runs the bus
  back to back. Transport tuning: measure on the cabinet with it on and off
  (`docs/BUS_MEASUREMENT.md`) before keeping it.
- On macOS libppuc's run thread is a time-constraint thread: normal threads'
  timed waits come ~45 % late there (a 4 ms wait takes 5.8 ms), so a Mac
  measured the loop slower than a Pi. Linux and Windows are unchanged.
- io-boards' board simulator reproduces both cadences; its `bus` events and
  `frame` events (`{"cmd":"frames","on":true}`) measure them.

## 11. Conventions

- C++: `.clang-format` in `ppuc`, `libppuc`, `io-boards` — format before
  committing.
- Lua rules API: `camelCase`, namespaced under `ppuc.`.
- Read the repo-local `AGENTS.md` in `ppuc`, `libppuc`, and `io-boards` before
  non-trivial work in those repositories.
- `main` is the baseline branch for every repository.
