# AGENTS.md

## Scope

This repository contains the PPUC host applications:

- `ppuc-pinmame`: the game runtime — PinMAME emulation, rules, media, and
  machine integration
- `ppuc-menu`: SDL3 machine/game launcher
- `ppuc-backbox`: standalone backbox/DMD display client
- `ppuc-bus`: the boards on the bus without a game - scan, firmware update,
  bench (`docs/PPUC_BUS.md`); the config tool's bus access

It sits above `../libppuc` and indirectly above `../io-boards`. It is the
application layer, **not** the protocol definition. Protocol changes belong in
`../io-boards` (wire format) and `../libppuc` (host transport).

Because `platforms/*/*/build.sh` transitively builds the whole C++ stack, this
repository is also the root of the build graph and the home of the stack-wide
documentation:

- `docs/STACK.md`: architecture, dependency/pin model, and build system across
  **all** PPUC repositories. Read this first for anything cross-repo.
- `docs/ASSESSMENT.md`: independent architecture review, current state, and the
  prioritized stabilization backlog.
- `docs/V2_PROTOCOL.md`: reference for the V2 wire protocol - framing, frame
  types, payload layouts, session lifecycle, timing, and a section recording
  known gaps. `io-boards/src/PPUCProtocolV2.h` remains authoritative.
- `tools/check-pins.sh`: resolves the transitive dependency pin chain, verifies
  each pin is on its repository's `main`, and reports local checkouts that drift
  from what is pinned. Run it before concluding that a cross-repo change took
  effect. While a change spans several repositories its pins cannot be on `main`
  yet; create a branch of the same name in each affected repository and the
  check accepts and reports them (`--branch NAME`, detected automatically from
  the current branch). `--branch ''` demands merged commits, which is what CI
  uses on `main` and on tags.

Repository-local reference documentation:

- `HANDBOOK.md`: **the operator's manual, and it must be kept up to date.** It
  is the one document written for the person who owns or runs a machine rather
  than for whoever is changing the code. Any change to something an operator
  sees or touches -- a key binding, a menu entry, an INI key, a game-folder
  path, what appears on the backbox screen, what a switch or button does -- is
  not finished until `HANDBOOK.md` says so. Design documents under `docs/`
  explain why something works the way it does and are no substitute: nobody
  standing at a machine reads them. When a feature's behaviour and the handbook
  disagree, one of the two is a bug; decide which before moving on.
- `README.md`: full CLI reference, game-folder layout, INI, Lua rules, build
  instructions
- `docs/RULES_AND_EFFECTS.md`: what Lua rules can do and the `ppuc.*` API
- `docs/INTERCEPTOR.md`: host-side interception of physical machine events
- `examples/ppuc-pinmame.ini`: the authoritative annotated INI reference
- `examples/rules.lua`, `examples/menu.txt`, `examples/t2.yml`

## Source Layout

- `src/ppuc.cpp` (~5k lines): main entry point. CLI parsing (`cargs`), INI and
  game-folder resolution, the `GameEngineHost` fan-out, runtime loop, bench
  test modes, ball search, switch refresh, DMD/translite setup, backbox server.
  The runtime is two loops on two threads: `RunSwitchThread()` (switches,
  rules, coils, a ROM-less engine) and the main loop (bus, media, screens,
  PinMAME's output sampling). Nothing on the switch thread may wait for the
  main thread; see "Host threads" in `docs/STACK.md`.
- `src/ThreadHandoff.h`: the queues the two threads meet in.
- `src/MachineState.*`, `src/Adjustments.*`, `src/SwitchReport.*`: what a
  machine keeps in the game folder's `state/` (on a cabinet, the USB stick):
  the operator's adjustments (PPUC's own and those Lua defines), the rules'
  machine memory (`ppuc.nvGet/nvSet`), and the switch report. Vendor-neutral,
  standard library only, written by the main thread only.
- `src/CoinDoor.*`: who the four coin door buttons belong to, decided on the
  switch thread before the rules and the engine see them.
- `src/tools/`: the service tools shared by `ppuc-pinmame` and the VPX plugin:
  `ToolsPage.h` (a screen as data, and the feed that hands it to the drawing
  thread), `AdjustmentsTool` (the Adjustments screen; no SDL, in `ppuc_tests`)
  and `ToolsCanvas` (drawing pages, panels, rows and help into any SDL
  renderer). `ppuc.cpp` keeps the machine-only tools and draws them with it.
- `src/PlayfieldMap.*`: the game folder's `playfield/playfield.yaml` (the config
  tool writes it beside `playfield/playfield.png`: every switch, lamp, flasher
  and coil with its position, x across, y from the flipper end). The switch,
  coil, lamp and flasher tests draw the picture right of their list with a dot
  per device (`DrawPlayfieldSpots` in `ppuc.cpp`); without the file they are
  the list alone. yaml-cpp, no SDL, in `ppuc_tests`.
- `src/GameEngine.h`: the engine seam. `GameEngine` (start/stop/update/poll/
  send-switch) and the `GameEngineHost` sink that everything else hangs off.
  Depends on nothing but the standard library, which is what lets `ppuc_tests`
  link engine-facing code.
- `src/PinmameEngine.*`: `GameEngine` over libpinmame. **Being replaced** by a
  plugin-based engine — see `docs/PLUGIN_MIGRATION.md`.
- `src/ScriptEngine.*` + `src/game/`: the ROM-less engine for electro-mechanical
  machines, driven by config and Lua rules.
- `src/LuaRulesEngine.*`: embedded Lua 5.4 rules engine exposing the `ppuc`
  namespace.
- `src/MediaPluginHost.*` (~2k lines): hosts VPX message plugins (PUP, B2S,
  AltSound) on the plugin bus of `../libvpxhost` (`vpxhost::PluginBus`, shared
  with the ColorizingDMD editor, pinned as `LIBVPXHOST_SHA`). Bus changes that
  are not PPUC-specific belong there; `src/PluginDir.*` keeps PPUC's plugin
  folder lookup.
- `src/AudioOutput.*`: SDL3_mixer background music, ducking against PinMAME and
  speech audio.
- `src/SpeechService.*`, `FliteSpeechService.*`, `ESpeakNgSpeechService.*`,
  `SpeechCliSupport.*`: speech callouts.
- `src/menu.cpp` → `ppuc-menu`; `src/backbox.cpp` → `ppuc-backbox`;
  `src/bus/BusTool.cpp` → `ppuc-bus`.
- `src/FirmwarePolicy.*`: which firmware image a board may be given
  (`FirmwareIsOutOfDate`, the newest image of a type, unvalidated board types),
  shared by ppuc-pinmame's startup update and ppuc-bus. A rule change happens
  there, with a case in `tests/test_firmware_policy.cpp`.
- `src/RulesAction.h`, `src/ppuc_version.h` (version macros parsed by CMake and
  CI), `src/xbrz/` (license/changelog only; the scaler itself lives in
  `libsdldmd`).

## Build And Validation

The platform scripts stage every dependency into `third-party/` and then run
CMake:

```shell
platforms/macos/arm64/build.sh                                 # full, pinned
cmake --build build                                            # incremental C++
```

`build.sh` packages the result into `ppuc/`: the three executables, the runtime
libraries, `pinmame-nvram-maps`, the VPX media plugins into `plugins/`, PPUC's
own VPX plugin into `vpx-plugins/ppuc/` (for VPX, not loaded by ppuc), plus the
board firmware of the pinned io-boards into `firmware/`, with `LICENSE` and
`THIRD-PARTY-NOTICES.md` beside them.
A change that ships a new library, plugin or data set, or moves a pinned
revision, updates `THIRD-PARTY-NOTICES.md` and `third-party/README.md` with it.
`build/` holds the raw CMake output. Binaries are linked with
`@rpath`/`$ORIGIN`, so they only run next to their staged runtime libraries.

CMake options: `PPUC_BUILD_MENU`, `PPUC_BUILD_BACKBOX` (both `ON`),
`PPUC_USE_KMSDMD` (use `libkmsdmd` instead of SDL/`libsdldmd`, for KMS-only
Linux targets), `ENABLE_SANITIZERS` (Debug, macOS/Linux).

**Feature detection is staging-driven.** Flite, espeak-ng, and SDL3_mixer are
compiled in only when their headers *and* libraries are present in
`third-party/`. Incomplete staging silently produces a reduced-feature binary
with only a CMake warning — check the configure log before assuming a feature
is broken at runtime.

Useful environment variables:

- `BUILD_TYPE=Debug`, `PPUC_VERBOSE=1`
- `PPUC_BUILD_VPINBALL_MEDIA_PLUGINS=0` to skip the expensive vpinball/FFmpeg
  plugin build
- `PPUC_BUILD_FIRMWARE=0` to skip building the board firmware into
  `ppuc/firmware`. It is also skipped, with a warning, when `pio` is not installed
- `LIBPPUC_SOURCE_DIR=../libppuc` and the other `*_SOURCE_DIR` variables build
  against a local checkout instead of the pinned archive. One variable per
  dependency, as in the rest of the VPX ecosystem; anything not named comes from
  its pin. There is no switch that adopts every local checkout at once — that
  existed and was removed, because deriving the paths from one workspace root
  silently mixed local sources with pinned ones whenever the repositories were
  not all siblings, which in this workspace they are not.

  These are exported, so a nested build sees them too: setting
  `LIBDMDUTIL_SOURCE_DIR` also redirects the copy `libsdldmd` stages.

Dependency pins live in `platforms/config.sh` (`PINMAME_SHA`, `VPINBALL_SHA`,
`LIBPPUC_SHA`, `LIBSDLDMD_SHA`, `LIBVPXHOST_SHA`, `LUA_VERSION`, `MINIZ_VERSION`, …), but three of the VPX plugin
dependencies are deliberately **not** pinned there. SDL_ttf, libaltsound and
ffmpeg are read from the staged vpinball tree by `ppuc_vpinball_pin`, and SDL
itself from libsdldmd by `ppuc_libsdldmd_sdl_sha`.

The rule is which process the library ends up in. SDL3 and SDL3_image are loaded
into PPUC's own process alongside the plugins, so they must be the build the
executable links — libsdldmd decides. SDL_ttf, libaltsound and ffmpeg are used
only by plugins, so vpinball decides. Copies of either kind kept here by hand
drifted in practice. Changes in `../libppuc` or
`../io-boards` do not reach a normal build until those pins are bumped.

CI is `.github/workflows/ppuc.yml`: win-mingw x64, macOS arm64, linux x64 and
aarch64, and VPX's plugin alone for win x64 and x86 with MSVC
(`platforms/vpx-plugin.sh`). macOS x64 is commented out. Linux builds on
`ubuntu-22.04` / `ubuntu-22.04-arm` with GCC 13 from the toolchain PPA, for
glibc 2.35; do not move it to a newer image without deciding to drop those
systems. Each Linux job packs its tree into an AppImage
(`platforms/linux/appimage/build.sh`: the staged `ppuc/` as it is, the
multi-call `AppRun`, libraries from the build machine beyond an exclude list,
libstdc++ in `compat/`) and runs `tools/test-appimage.sh` on it, on the runner
and in `debian:bookworm-slim`. A program or folder added to the staged tree
that the AppImage should offer needs a command in `AppRun`.

Tests build with `-DPPUC_BUILD_TESTS=ON` and run under `ctest`, in these tiers:

- `ppuc_tests` — units. Must keep linking without libppuc, libpinmame,
  yaml-cpp, SDL or DMDUtil; when a unit needs one of those, split the
  dependency-free logic into its own translation unit rather than linking it.
- `ppuc_plugin_smoke` — drives `PluginBus` and `MediaPluginHost` headlessly
  against `tests/fakectl`, a stub CTLPI provider. Needs SDL, hence a separate
  target.
- `ppuc_tmwrp_coldstart` — the only test that runs a real ROM. Boots Time Warp,
  presents a ball in the outhole, a coin and the start button, and asserts the
  ball-release coil energizes. This is the sole end-to-end coverage of
  `PluginEngine`'s 1 kHz solenoid poll thread and its quiesce gate: a wedged
  poll thread and an idle attract-mode machine both look like silence, so the
  test makes the ROM produce an edge on demand. Skips itself when `ppuc_games`
  is not checked out beside this repo.
- `ppuc_bus_smoke` (`tests/integration/bus_smoke.sh`) — ppuc-bus on the board
  simulator: scan, update plan, a transfer and the board coming back, the
  bench's coil limits. Packaged `ppuc/ppuc-bus` or `PPUC_BUS`.
- `ppuc_sim_smoke` (`tests/integration/sim_smoke.sh`) — ppuc-pinmame with a
  ROM-less Lua game on io-boards' board simulator (`--serial sim:<socket>`):
  the firmware of every board, built for the host, configured over a
  simulated RS485 bus. Asserts that every board answers and takes its
  configuration, no board refuses a setting, crashes or loses bytes, the bus
  sees no collision, the attract mode shows on the LED strings, and a switch
  pressed on a board reaches the game; prints the output frames per second and
  the switch chain's time. Uses Dirty Harry's Lua variant
  (`../PPUC_Game_Dirty_Harry/out/bench`, `PPUC_SIM_GAME`) and `ppuc/sim` or
  `PPUC_IO_SIM`; skips without them or with a libppuc that has no `sim:`
  transport.

`build.sh` packages the board simulator of the pinned io-boards into
`ppuc/sim/` (`ppuc_build_board_simulator`, after the firmware, macOS and Linux,
skipped without `pio`, with `PPUC_BUILD_FIRMWARE=0` (unless
`PPUC_BUILD_SIMULATOR=1`, as in CI, whose firmware job builds the images) or
`PPUC_BUILD_SIMULATOR=0`, and for an io-boards from before it). See io-boards
`docs/SIMULATOR.md`.

Testing a ROM other than the game folder's own — the way to exercise the DMD,
since only Time Warp has a complete game folder: point `--game` at a folder whose
`pinmame/roms` holds (or symlinks) the ROM library, and pass `--rom <name>`. The
board mapping will be wrong for that ROM, which does not matter for display work.

There is no `--pinmame-path` (nor `[Paths] PinmamePath`) any more: the PinMAME
plugin probes `<tabledir>/pinmame/roms` first and only falls back to the
`PinMAMEPath` setting PPUC hands it, so with a package's own `pinmame/roms` the
option was silently ignored.

Format with `.clang-format` before committing.

## Configuration Model

One game = one PPUC package (a table folder with the game in `ppuc/<game>/`),
passed as `--game <dir>`. `ppuc-pinmame` derives `io-boards.yaml`, `ppuc.ini`,
`rules/*.lua`, `music/`, translite images, `<rom>.directb2s`, the PUP pack, and
`pinmame/{roms,nvram,cfg,altsound,altcolor}` from that single path. See
`README.md` for the full layout.

Precedence: built-in defaults → INI values → dedicated CLI options. Paths are
not settings: `ppuc.ini` names none (`src/ObsoleteIniKeys.h` lists the keys of
the older layouts, reported once at start as "ignored"; config-tool-qt's
`model::isObsoleteIniKey` strips the same ones). Of the matching command-line
options only `--config`, `--rom`, `--serial` and `--rules` remain, as one-run
diagnostic overrides.

The INI is consumed twice: `ppuc.cpp` parses `[Game]`, `[Paths]`, `[Backbox]`,
`[Runtime]`, `[Speech]`, `[BenchTest]`, `[Translite]`, `[VirtualDMD]`, while the
same file is handed to `libdmdutil` (`dmdConfig->parseConfigFile()`) for
`[ZeDMD]`, `[ZeDMD-WiFi]`, `[ZeDMD-SPI]`, `[Pixelcade]`, `[PIN2DMD]`, `[PinDMD3]`,
`[OutputFilters]`. Keep `examples/ppuc-pinmame.ini` in sync when adding keys,
and check whether `../config-tool` should export the new key.

## Working Notes

- `src/ppuc.cpp` is the main runtime entry point for machine behavior.
- Bench test modes (`--switch-test`, `--coil-test`, `--lamp-test`, `--gi-test`,
  `--flasher-test`) depend on `libppuc` behavior. If a regression appears there,
  inspect `../libppuc/src/PPUC.cpp` and `../libppuc/src/RS485Comm.cpp` first.
- GI follows PinMAME on WPC, Whitestar and SAM (`RomDrivesGi` in
  `src/GiString.h`).
  On the other platforms it is forced on from `libppuc` — older systems such as
  System 6 do not report usable GI. On Whitestar and SAM `libppuc` turns it on as
  well, and the ROM's relay takes over from there.
- Host-side ball search lives here, not in `libppuc`. It is **disabled by
  default** (`--ball-search` / `Runtime.BallSearch`) because newer ROMs
  implement their own search, and it only pulses coils marked
  `ballSearch: true` in the game YAML.
- Switch refresh is always active (`--switch-refresh-idle-ms` /
  `Runtime.SwitchRefreshIdleMs`, default 15000, must be > 0). Switches marked
  `button: true` are ignored for the idle decision, and a held button suppresses
  ball search so a player can trap a ball on a raised flipper.
- Runtime output/switch-poll cadence is `--output-frame-interval-ms` /
  `Runtime.OutputFrameIntervalMs`, default 4 ms: the quiet time after each
  switch chain, unless `--output-frame-fixed-rate` /
  `Runtime.OutputFrameFixedRate` makes it the period (with
  `Runtime.OutputFrameMinGapUs`, default 500 us, after the chain). Off by
  default; see docs/STACK.md *Output frame pacing*.
- `--skip-boards <csv>` forces configured boards virtual for fast bench testing.
  Skipped boards receive no config frames and are omitted from direct
  lamp/coil/switch test walks.
- `--close-coin-door` is a **virtual-board override only**. If the configured
  coin-door switch belongs to a physically present board, `ppuc` must ignore the
  override and report that ownership stays with hardware. This keeps one game
  config usable for both cabinet and bench without turning host-side switch
  injection into a global override mechanism.
- `--hard-reset` selects `ResetFrame` instead of the default soft
  `RestartFrame` board startup.

## Lua Rules

Rules are ordinary Lua scripts defining handlers on the `ppuc` namespace, loaded
from `<game>/rules/*.lua` when `Runtime.Rules=true`, or from an explicit
`--rules <path>`. Directory loading is non-recursive, in filename order, and
fails on the first load or runtime error. All rule files share one Lua state, so
use `local` unless a global is intentional. When several files define the same
handler, all of them run in load order.

Handlers: `onSwitchChanged`, `onLampChanged`, `onCoilChanged`, `onBallChanged`,
`onPlayerChanged`, `onRulesUpdate`.

Capability groups (see `README.md` / `docs/RULES_AND_EFFECTS.md` for the full API):

- state: `switchState`, `lampState`, `coilState`, `currentBall`, `currentPlayer`,
  `attractMode`
- named states, history, sequences, switch groups: `setState`, `clearState`,
  `stateActive`, `triggerHistory`, `triggerSequence`, `onlyOnceEvery`,
  `switchGroupState/Closing/Opening`
- outputs: `pupTrigger`, `serumScene`, `soundCommand`, `speech`, `effectTrigger`, `pulseCoil`,
  `blinkLamp`, `stopBlinkLamp`, `setGiProgram`, `setLampColor`
- interceptor: `suppressSwitch`, `sendSwitchToCpu`
- scheduling: `after(delayMs, fn)` — does not sleep inside the PinMAME loop; the
  callback runs from the normal rules update tick

`ppuc.effectTrigger(...)` reaches board-local effects through `libppuc` as a
runtime event with source `EVENT_SOURCE_EFFECT`, transported as a v2
`kFrameTrigger`. The game YAML effect block must declare a matching
`trigger.source: F` plus `trigger.name` or `trigger.number`.

`ppuc.soundCommand(cmd [, board])` (under either engine) goes to
`MediaPluginHost::SendSoundCommand`, which splits the pack's command number into
the bytes a ROM of the game's hardware generation writes (`src/AltSoundCommand.*`)
and broadcasts them on `PMPI_EVT_ON_AUDIO_CMD`. For a ROM-less game the host also
answers AltSound's `PMPI_GET_MACHINE_STATE` with `[Game] AltSoundHardware`.

`ppuc.setGiProgram(...)` (GI mode colors of custom games, under either engine)
goes to `PPUC::SetGiColorProgram` in libppuc, which sends io-boards'
`kAdminGiProgram` once per change; the boards render cycle and fade themselves.
`ppuc.setLampColor(lamp, color)` (an RGB insert's color, under either engine)
goes to `PPUC::SetLampColor` / `ResetLampColor`, sent as io-boards'
`kAdminLampColor` once per change, one lamp per run-loop pass. In VPX the
plugin's controller keeps it (`Controller.ChangedLampColors`,
`Controller.LampColor(n)`, VBScript RGB order, -1 = the table's own) and the
table's script has to apply it to its light. The same for GI color programs:
the plugin runs them with `ppuc::v2::GiProgramColorAt` on the game clock
(`Controller.ChangedGIColors`, `Controller.GIColor(n)`, numbered as
`GIString`).

The original ROM still owns scoring, lamp logic, solenoid timing, switch matrix
behavior, ball flow, and attract/game mode. Rules add presentation and extra
behavior around that baseline.

This replaced the old `--pup-triggers` rule-file format and the separate
`--speech-file`; both are gone.

## Cross-Layer Findings To Remember

- `libppuc` switch-chain timing directly affects visible gameplay and output
  quality here, not only switch diagnostics. After relaxing host-side
  switch-reply timing and making session resync less aggressive, lamp
  attract-mode animation became visibly correct again.
- Practical implication: if lamps, GI, or switch tests look "mostly alive but
  wrong", do not assume the bug is in `ppuc`. Check whether `libppuc` is
  thrashing v2 session resync or timing out on switch replies.
- For games with more IO boards, treat switch-chain timing as a transport tuning
  area that can affect normal runtime presentation.

## Virtual Boards

- Virtual/missing board support lives in `../libppuc`. Presence comes from an
  explicit `ConfigAck` handshake at startup, not from later switch traffic.
- `ppuc` contributes the operator-facing overrides: `--skip-boards` and
  `--close-coin-door`.
- Keep host-side switch injection scoped to switches owned by virtualized
  boards.
