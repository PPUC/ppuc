# PPUC as a Visual Pinball X plugin

Status: **phase 1 in progress**, branch `vpx-plugin`.

Phase 1 progress. Each piece is in `src/runtime/`, has its own tests, and is
used by `ppuc-pinmame`:

- [x] `InterceptorOutputs`: rules/engine arbitration of coils and lamps, behind a `Sink`
- [x] `GameRulesBridge`: the GameCore → `ppuc.on*` event table, and the assist service step
- [x] `RulesScripts`: finding the rules scripts and their load order
- [x] `MachineStore` + `MachineAdjustments`: `state/` persistence and PPUC's machine adjustments
- [x] `LoadMachineBaseConfig`: the `emGame:`, `tilt:` and `ballSave:` blocks in one call
- [x] `GameRulesBridge` phases on a `RulesParts` bundle: switch decision,
      ball/player/game-running notifications, assist step, the script engine's
      `MachineIo`, and attaching the rules to the engine
- [x] `ScriptGameRuntime` + `ScriptRuntimeHost`: the complete ROM-less game
      for a host other than ppuc-pinmame, with one injected clock driving
      GameCore, rules, assist, interceptor and store; tested end to end
- [x] `game.yaml`: the game's definition apart from the wiring, so a game
      runs without an `io-boards.yaml`; older game folders still load
- [x] Trinity (`config/game.yaml`, assembled rules) starts and plays a ball
      in `ScriptGameRuntime` without any board file
- [ ] Bench check of `ppuc-pinmame` on a ROM-less game (Trinity) and a ROM game
- [ ] config-tool exports `game.yaml` instead of the blocks in `io-boards.yaml`

`ppuc-pinmame` does **not** run `ScriptGameRuntime` itself, deliberately. Its
switch thread serves both engines and interleaves hardware steps (ball search,
trough watch, board flippers, scoreboard facts, the bench model) between the
shared phases. It calls the same shared phase functions in the same order, so
the two hosts cannot drift on what the rules see, but the loop stays its own.

Still host-specific, for phase 2: switch groups (libppuc parses them from
`io-boards.yaml`; the plugin has to read them itself), and the `[Game]`
`AltSoundHardware` generation for sound commands.

## Goal

Run PPUC's ROM-less Lua games (`Engine = script`) inside Visual Pinball X, the
way VPX runs ROM games through its PinMAME plugin. The first target is Trinity
on the *Dirty Harry (Williams 1995)* table (`dh_lx2`, a stock `WPC.VBS`
table).

## Why this fits

- VPX's PinMAME support is itself a plugin: `plugins/pinmame` registers a
  script class with the VPinMAME controller surface and maps the COM ProgID
  onto it with `SetCOMObjectOverride("VPinMAME.Controller", …)`. It publishes
  DMD, audio and controller information through the controller plugin API,
  which the Serum, AltSound, PUP and B2S plugins consume.
- `controller.vbs` already loads controllers that are not VPinMAME (P-ROC)
  behind the same `core.vbs`/`WPC.VBS` scripts.
- The engine is already separate from the host: `GameEngine`/`GameEngineHost`
  (`src/GameEngine.h`), `ScriptEngine::MachineIo`, and `LuaRulesEngine`'s
  callbacks. `ScriptEngine`, `GameCore`, `LuaRulesEngine`, `LuaGameApi`,
  `PlayfieldAssist`, the `dmd/` canvas and `AudioMixer` need only Lua and
  yaml-cpp. They already link into `ppuc_tests` without libppuc, SDL or
  DMDUtil.
- Trinity uses Dirty Harry's WPC numbers for switches (including the
  Fliptronic switches at 111+), lamps and coils. The table's
  `Controller.Switch(n)` and `SolCallback(n)` therefore map one to one.

## Architecture

```
VPX table script (core.vbs / WPC.VBS, unchanged)
   │  Controller.Switch(n)=…, ChangedLamps, ChangedSolenoids, ChangedGIStrings
   ▼
plugin-ppuc  (new, MODULE library in this repo)
   ├─ PPUC_Controller script class  → ProgID "PPUC.Controller"
   ├─ VpxRuntimeHost: switches in; coil/lamp/GI state tables and change lists out
   ├─ engine thread: ScriptGameRuntime tick (≈1 kHz)
   ├─ CTLPI display source  ← DmdCanvas (128x32)
   ├─ CTLPI audio source    ← AudioMixer (effects, music, speech)
   └─ ControllerDef provider (PMPI_GAMEID_PREFIX + rom id)
        → VPX's own AltSound / PUP / Serum / B2S plugins bind as they do for PinMAME
   ▼
ScriptGameRuntime  (new, extracted from ppuc.cpp, shared with ppuc-pinmame)
   GameConfig + PlayfieldAssist + Adjustments + MachineMemory
   ScriptEngine(GameCore, DMD) + LuaRulesEngine + interceptor
```

## Phases

### 1. Extract a host-neutral runtime from `ppuc.cpp`

At present the script-engine setup and tick are file-static code in `ppuc.cpp`
(12.6k lines) and run on globals (`pPpuc`, `pLuaRulesEngine`,
`pMediaPluginHost`, `pDmd`, `pAudioOutput`, `opt_*`). Move them into
`src/runtime/ScriptGameRuntime.{h,cpp}`, with a `ScriptRuntimeHost` interface
for everything machine- or media-specific:

| `ppuc.cpp` today | Moves to |
|---|---|
| 10559-10683 GameConfig, assist and adjustment loading; 6329-6569 machine state | `ScriptGameRuntime::Load(gameDir, options)` |
| 11325-11501 Lua callback wiring | runtime, calling `ScriptRuntimeHost` (sound file, speech, trigger, Serum scene, sound command, GI program) |
| 11772-11840, 11936-11985 engine construction and load order | runtime |
| 8538-8800 `PpucEngineHost` sinks, 8806-8931 event dispatch and assist service | runtime (game state) + host (outputs) |
| 9157-9204 switch path, 9401-9525 per-pass service | `ScriptGameRuntime::OnSwitch` / `Tick(nowMs)` |
| 782-975 `InterceptorOutputOverrides` | taking an output interface instead of `PPUC*` |
| `SDL_GetTicks` in the switch path, trough watch and switch hold | an injected clock |

`ppuc-pinmame` then runs on the runtime, through a `PpucRuntimeHost` that
does what the globals do now. This is a **behaviour-preserving refactor of
the code that drives real machines**. It lands in its own commits, with
`ppuc_tests` cases added before the move, and has to be checked on the bench
before the plugin depends on it. The PinMAME engine path stays in `ppuc.cpp`.

### 2. Plugin skeleton and controller surface

- `plugins/ppuc/plugin.cfg` (id `PPUC`) and a CMake `MODULE` target
  `plugin-ppuc`, built like `tests/fakectl`. It is built against the
  vpinball SDK at `VPINBALL_SHA` and statically links Lua and yaml-cpp.
  Windows x64/x86, macOS and Linux, as with ppuc's other platforms.
- A `PPUC_Controller` class that covers what `core.vbs`/`WPC.VBS` and this
  table call:
  - `GameName`, `Run`, `Stop`, `Pause`, `Running`
  - `Switch()`, `Lamp()`, `Solenoid()`, `GIString()`
  - `ChangedLamps`, `ChangedSolenoids`, `ChangedGIStrings`
  - `SolMask`, `Version`
  - no-op stubs for the display and option properties: `ShowDMDOnly`,
    `HandleKeyboard`, `Games(…).Settings`, `DIP`, …
- Game folder lookup:
  1. `<table dir>/ppuc/<game>/`
  2. the `GamesPath` plugin setting
  
  The folder holds `game.yaml` (the game: `emGame:`, `tilt:`, `ballSave:`)
  and the assembled `rules/`; no `io-boards.yaml`, since VPX has no boards.
  For Trinity that is `config/game.yaml` and `out/rules` from
  `tools/assemble.sh`.
- Machine memory and adjustments go to a per-game `state/` folder beside the
  game, as on the machine.

### 3. Engine thread and the playfield

- The runtime ticks on a plugin thread. Switch writes come in from the script
  thread through a lock-free queue. Coil, lamp and GI states go out as state
  tables plus change lists, the way PinMAME's `Changed*` works.
- **Flippers.** On a machine the io-boards fire flippers, slings and jets.
  In VPX the table's physics fires slings and jets, but the Fliptronic
  flipper solenoids have to come from the controller. The plugin derives
  them from the `fastFlip` entries in `io-boards.yaml`: button switch →
  flipper coil, gated on ball in play and not tilted, as `BoardFlipperGate`
  does. This replaces the tilt-inhibit switch.
- Ball search is left to the table. VPX balls do not get stuck the way real
  ones do.

### 4. Display and media

- `DmdCanvas` → CTLPI display source (luminance, 128x32). VPX's DMD, B2S and
  Serum plugins consume it.
- A ControllerDef provider, the same as `MediaPluginHost` with
  `provideController`, publishes `PMPI_GAMEID_PREFIX + "dh_lx2"`, so that
  AltSound, PUP (`trinity/pup/dh_lx2`) and Serum bind unchanged. The pieces
  to port from `MediaPluginHost.cpp`:
  - sound commands → `PMPI_EVT_ON_AUDIO_CMD`, via `AltSoundCommand`
  - 'D' triggers → `B2S`/`OnStateChange:1`
  - Serum scenes → the scene message
  
  These go onto VPX's bus instead of libvpxhost's.
- Sound effects, music and speech → `AudioMixer` → a CTLPI audio source.
  Flite links statically. eSpeak-ng is optional.
- **Scoreboard: deferred.** It draws with SDL3/SDL3_ttf. A later step can
  render it off-screen into a second (RGB) display source for the
  backglass.

### 5. Converting the table

The `.vpx` is not committed here. It belongs with the game (`ppuc_games`) or
is distributed as a patch to the original, with its author's permission. The
script changes are:

```vbs
' instead of: LoadVPM "01560000", "WPC.VBS", 3.36
LoadPPUC "WPC.VBS", 3.36   ' small Sub in the table: LoadController "VPM"-equivalent,
                           ' then Set Controller = CreateObject("PPUC.Controller")
Const cGameName = "trinity"
```

The rest of the table stays as it is. That includes the gun mech simulation
(switches 76/77), which the table script already drives itself. Artwork is a
separate, non-code task.

### 6. Tests

- `ppuc_tests`: runtime cases (load, switch path, tick ordering) with an
  injected clock and a fake `ScriptRuntimeHost`.
- `ppuc_plugin_smoke`-style test: load `plugin-ppuc` through libvpxhost,
  create `PPUC.Controller` from the script class registry, run Trinity's
  rules, and check the flow switch → coil → `ChangedSolenoids`.

## Open decisions

1. Extract a shared runtime (phase 1, recommended), or copy the wiring into
   the plugin and accept drift?
2. Scoreboard in the first version, or after it?
3. Where the converted table and its script patch live (`ppuc_games/trinity`,
   or the Trinity repo).
