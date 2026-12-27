# PPUC as a Visual Pinball X plugin

Status: **phase 2 done, the scoreboard shown in VPX; AltSound and PUP wired; Trinity plays in VPX**, on `main`.

**Releases.** `build.sh` stages the plugin into `ppuc/vpx-plugins/ppuc/`
(`ppuc_stage_vpx_plugin`): the plugin, `plugin.cfg`, yaml-cpp beside it, the
game kit in `lua/kit` (without add-ons: a game carries its own) and the
license texts. A tagged CI run also releases it as
`ppuc-vpx-plugin-<tag>-<platform>-<arch>.zip`, which unzips to `ppuc/` and
the installer for its platform (`src/vpxplugin/install/`: `install.command`,
`install.sh`, or `install.bat` with `install.ps1`). The installer, like
config-tool-qt's `Run -> Install PPUC Plugin Into Visual Pinball X...`, copies
`ppuc/` into `plugins/` of VPX's settings folder, never into VPX's signed app,
switches PPUC, PUP and AltSound on in its `VPinballX.ini`, and on macOS takes
the quarantine off. Checked 2026-12-13 with VPX 10.9.0's nightly
`VPinballX_BGFX.app`: the plugin loads from
`~/Library/Application Support/VPinballX/10.9/plugins/ppuc`. `plugin.cfg`'s version is ppuc's
(`src/ppuc_version.h`). SDL3 and SDL3_ttf are VPX's, so the plugin
needs a VPX at least as new as the `VPINBALL_SHA` ppuc builds against.
SDL3_image is VPX's on macOS (`Contents/Frameworks`). On Linux and Windows VPX
ships it only in the folders of the plugins that use it (`plugins/pup`,
`plugins/flexdmd`), so it goes beside the PPUC plugin as well; a tester on
Linux found the plugin loading only with a copy taken from PUP's folder.
`tools/check-vpx-plugin-deps.sh`, run by CI on every staged plugin, fails
when the plugin or a library beside it needs one that is neither beside it,
nor in VPX's own folder, nor the system's.

**Windows** has no ppuc build with MSVC, VPX's own toolchain there, so the
plugin is built on its own: `platforms/vpx-plugin.sh win x64|x86` stages only
Lua, yaml-cpp (libppuc's `YAML_CPP_SHA`) and vpinball's plugin headers and
builds CMake's `PPUC_ONLY_VPX_PLUGIN`, which defines the plugin and nothing
else. CI's `vpx-plugin` job releases `ppuc-vpx-plugin-<tag>-win-x64.zip` and
`-win-x86.zip`; the MinGW build no longer releases a plugin. VPX has no
yaml-cpp, so it is linked into the Windows plugin statically: one DLL, nothing
to clash with another plugin's yaml-cpp. (A DLL beside the plugin would be
found too: VPX loads a plugin with its folder as the DLL directory,
`SetDllDirectoryW` in `player.cpp`.) The scoreboard draws with VPX's SDL, SDL_image and SDL_ttf, as on macOS: the
plugin links to VPX's DLLs by their names (`SDL364.dll`, `SDL3_image64.dll`,
`SDL3_ttf64.dll`; `SDL3.dll` and so on for x86) through import libraries the
script makes with `lib.exe` from the export lists (`src/*.sym`) of the SDL
sources at vpinball's own pins, which also give the headers. Windows finds
`SDL364.dll` and `SDL3_ttf64.dll` in VPX's folder, already loaded by VPX.
`SDL3_image64.dll` is not there, so the script builds it as VPX does (VPX's
revisions of SDL and SDL_image, its DLL names and options) and it goes beside
the plugin. The plugin, yaml-cpp and that DLL link the C runtime in, as VPX
and its own plugins do (`MSVC_RUNTIME_LIBRARY`), so none of them needs the
Visual C++ Redistributable. Not yet loaded in VPX on Windows.

**The web** (VPX's WebAssembly build, `PLATFORM=wasm`, `ARCH=wasm64`) loads
no plugins at run time: VPX builds every plugin there as a static library,
links them all into its executable and registers them by name in a fixed
list in `src/core/player.cpp` (`#elif defined(__EMSCRIPTEN__)`). There is no
plugin folder and no `plugin.cfg`, so PPUC's plugin reaches the web only in a
VPX built with it.
`platforms/vpx-plugin.sh wasm wasm64` builds the plugin with Emscripten
(`EMSCRIPTEN_VERSION` in `platforms/config.sh`, the one VPX's CI uses; source
`emsdk_env.sh` first). It compiles with VPX's web flags (`-pthread
-fwasm-exceptions -m64`: 64-bit memory, threads, WebAssembly exceptions) into
`build/wasm-wasm64` and stages `ppuc/vpx-plugins/ppuc-wasm/`:
`plugin-ppuc.a`, `libyaml-cpp.a` (built with `emcmake` at libppuc's
`YAML_CPP_SHA`), the game kit in `lua/kit`, and what VPX's build needs to take
them in. That is `vpinball-ppuc.cmake`, an initial cache script for VPX's
configure (`-C`), which sets `VPX_EXTRA_STATIC_PLUGINS=PPUC`, the two
libraries in `VPX_EXTRA_STATIC_PLUGIN_LIBS`, and in
`VPX_EXTRA_STATIC_PLUGIN_LINK_OPTIONS` the preload of the kit to
`/plugins/ppuc/lua/kit` in VPX's virtual file system (`PPUC_LUA_KIT_DIR` on
the web). Those variables are a generic hook for static plugins from outside
VPX's tree: VPX links the libraries and registers each id's
`<Id>PluginLoad`/`<Id>PluginUnload` after its own plugins. VPX has them since
vpinball/vpinball#4721, so the build takes VPX at `VPINBALL_SHA` unchanged.
SDL3, SDL3_image and SDL3_ttf are VPX's: the script
fetches only their headers at VPX's pins, into
`third-party/build-libs/wasm-wasm64/include`. Everything the web build
fetches goes there, searched before `third-party/include`, so it never
replaces what a macOS or Linux build on the same machine staged.
Lua and dr_mp3 compile in as everywhere. The game's 1 kHz thread and the
scoreboard painter are `std::thread`s on VPX's pthread pool, and the
scoreboard draws with SDL's software renderer into a surface, as on the
desktop.
`platforms/wasm/wasm64/build-vpinball.sh` builds such a VPX: VPX at
`VPINBALL_SHA` (or a copy of `VPINBALL_SOURCE_DIR`) in
`external/wasm-wasm64/vpinball`, patched, with VPX's own
`platforms/wasm-wasm64/external.sh` (slow the first time) and VPX's configure
plus `vpinball-ppuc.cmake`. The result is VPX's web folder in
`build/wasm-wasm64` of that tree. In the browser a table folder is
copied to `/tables/<folder>/`, so `<table>.ppuc.yaml` and `ppuc/` beside the
table are found as on the desktop. The hook registers an extra static
plugin's `[Plugin.<id>] Enable` with `true` as its default, as VPX's own
built-in plugins have it (`Settings_properties.inl`): there is no installer
on the web to switch it on, and `Enable = 0` in VPinballX.ini or the table's
`.ini` still switches it off.
CI builds it in the `vpx-web` job of `.github/workflows/ppuc.yml`, modelled
on VPX's own `build-wasm`: Emscripten `EMSCRIPTEN_VERSION` from emsdk on
`ubuntu-26.04`, then `build-vpinball.sh`. VPX's web dependencies
(`external/wasm-wasm64/vpinball/external`) are cached under VPX's own key, a
hash of its `platforms/config.sh` and `platforms/wasm-wasm64/external.sh` at
`VPINBALL_SHA` (plus the Emscripten version), and saved slimmed only after a
successful build and not from pull requests. The job stages VPX's web folder
as VPX's job does (`vpinball.html`, `.js`, `.wasm`, `.data`, `sw.js`, the
Monaco editor and the table templates) with the licences, uploads it as
`ppuc-vpx-web-<tag>`, and the release job zips it as
`ppuc-vpx-web-<tag>.zip`. Its build errors become `::error` annotations.

Playing it: unzip `ppuc-vpx-web-<tag>.zip` and serve the folder over
`https://` or from `localhost` (a service worker needs one of them), for
example `python3 -m http.server 8000` in it and
`http://localhost:8000/vpinball.html` in Chrome or Edge. Threads need the
page to be cross-origin isolated; `sw.js`, VPX's service worker, adds the
`Cross-Origin-Opener-Policy` and `Cross-Origin-Embedder-Policy` headers,
and the page reloads itself once when it starts without them. Then
**Open table folder** and pick the folder with the `.vpx`, its
`<table>.ppuc.yaml` and `ppuc/` (and `pupvideos/`, `altsound/` and so on
if the table has them); it is copied to `/tables/<folder>/`. **Open
table file** takes the same folder as a `.zip`, as `ppuc-config table`
writes it. PPUC, B2S, PUP and AltSound are on by default.
Chrome and Edge save NVRAM, high scores and table settings back into the
folder; other browsers keep them until the page closes. No table ships with
the build.
Checked 2026-12-13 with Emscripten 6.0.13 and the in-app Chromium browser
(built again 2026-12-21 with 7.0.5, not played),
from a local server sending the cross-origin isolation headers threads need.
The test copied Trinity's table folder without `pupvideos/`, `pinmame/` and
`cache/`, with PPUC and B2S enabled in its `ppuc_trinity.ini`. The plugin
side-loads Trinity, finds the kit at `/plugins/ppuc/lua/kit`, hosts the B2S
and draws the scoreboard. A coin and start begin a game (BALL 1, PLAYER 1 on
the DMD). None of the plugin's or yaml-cpp's strong symbols is defined
elsewhere in VPX's web link, which matters because VPX links there with
`--allow-multiple-definition`.
Checked again 2026-12-15 with the Pages build of `PPUC/vpinball-web` and
Trinity's `ppuc_trinity.zip` from `ppuc-config table`, whose `.ini` has no
`[Plugin.PPUC]`: before the default the log said `Plugin PPUC was found but
is disabled`, so neither the scoreboard nor a game came up.
Sound and PUP, checked 2026-12-14 the same way with the whole table folder
(PUP videos and AltSound pack included), the page's Web Audio output tapped
and measured:
- PUP's scene videos play, with their sound. With `[Backglass]
  BackglassOutput = 2` and `Priority.PPUC_Scoreboard` above PUP and B2S in
  `[Backglass]` and `[ScoreView]` (as on a cabinet, see the handbook), the
  Backglass window shows the B2S art and ScoreView shows the scoreboard with
  the scene video in its window.
- AltSound: with PUP off, the attract mode is silent and the game start
  sounds through the pack.
- `ppuc.playSound` (dr_mp3 and an SDL audio stream of the plugin's own) plays
  an MP3 at the moment the rules ask for it, and the coin door's warning tone
  sounds every 6 s while the door is open in a game.
- The service tools and the coin door notice draw their text with VPX's
  `/assets/LiberationSans-Regular.ttf`: the browser has no system font
  (`uistyle::kFontCandidates`).
- On the web every file read from a thread other than the browser's main
  thread waits for it. The scoreboard opened its font by name for every
  size, so FreeType read glyph data from the file as it drew: with the page
  in front, the first picture took 107 s. The board and the tools now read
  the font and pictures whole, once, and decode them from memory
  (`Scoreboard.cpp`, `LoadTexture`): 0.5 s.
- VPX places an embedded window in pixels of the playfield window. Trinity's
  `ppuc_trinity.ini` places ScoreView for a 2560-pixel-wide screen, which
  in a browser window is off the side: set `ScoreViewWndX` for the window.
Not yet checked: a full game.

**Goal of the first milestone:** Trinity playable in VPX on the Dirty Harry
table as it looks today, with Trinity's Full HD scoreboard on a VPX window.
VPX is the test bench for the Lua game; the real machine follows once the
important issues are fixed.

Phase 2 (`src/vpxplugin/`):

- [x] `plugin-ppuc` (id `PPUC`) registers `PPUC.Controller` with the VPinMAME
      surface `core.vbs`, `WPC.VBS` and the Dirty Harry table use
- [x] `VpxGameController`: game folder lookup, the game on a 1 kHz thread,
      switch queue, lamp/solenoid/GI states and change lists, pause
- [x] the DMD as a CTLPI display source (128x32, LUM32F)
- [x] `ppuc_vpx_plugin_smoke`: loads the plugin on libvpxhost's bus and drives
      `PPUC.Controller` by name like a table; unit tests for the controller

Next, in this order (phases 3-5 below, reordered for the milestone):

1. [x] Side-loading: the table and the Lua stay unchanged. A
   `<table>.ppuc.yaml` beside the table names the game folder, and the
   plugin answers that table's own `VPinMAME.Controller` (see "5. The
   table" below). Trinity's `tools/vpx.sh` writes it and side-loads the game
   from the Trinity repository. Through the plugin, Trinity starts, serves a
   ball and runs its rules, and it starts in VPX 10.8.1 on the unchanged
   table; play-testing in VPX is next.
2. [x] The scoreboard on VPX's Backglass window (see "Scoreboard" below):
   the game folder's `scoreboard/scoreboard.yaml`, drawn with live scores
   from the game, over PUP's scene videos.
3. Sound: [x] AltSound and PUP through a published controller (see
   "AltSound and PUP" below); [ ] effects, music and speech as an audio
   source; [ ] Serum scenes.
4. [x] The service tools over the scoreboard, from the table's coin door
   keys, with the machine's Adjustments screen (see "Service tools" below).


Phase 1. Each piece is in `src/runtime/`, has its own tests, and is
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
- [ ] Bench check of `ppuc-pinmame` on a ROM-less game (Trinity: done,
      2026-12-12, with its PUP videos) and a ROM game
- [ ] config-tool exports `game.yaml` instead of the blocks in `io-boards.yaml`

`ppuc-pinmame` does **not** run `ScriptGameRuntime` itself, deliberately. Its
switch thread serves both engines and interleaves hardware steps (ball search,
trough watch, board flippers, scoreboard facts, the bench model) between the
shared phases. It calls the same shared phase functions in the same order, so
the two hosts cannot drift on what the rules see, but the loop stays its own.

Still host-specific: switch groups (libppuc parses them from `io-boards.yaml`;
Trinity uses none, so the plugin passes none), and the `AltSoundHardware`
generation for sound commands, which the side-load file names
(`altsoundHardware:`).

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

- `src/vpxplugin/plugin.cfg.in` (id `PPUC`, version from `src/ppuc_version.h`) and a CMake `MODULE` target
  `plugin-ppuc`, built like `tests/fakectl`, against the vpinball SDK at
  `VPINBALL_SHA`. Lua is compiled in; yaml-cpp is copied beside the plugin
  (`@loader_path` / `$ORIGIN`). CMake option `PPUC_BUILD_VPX_PLUGIN`.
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
  thread through a queue. Coil, lamp and GI states go out as state
  tables plus change lists, the way PinMAME's `Changed*` works.
- **Custom mechs.** A table's `cvpmMech` (core.vbs) is emulated by the
  controller, not the table: `Controller.Mech(...)` sets it up,
  `GetMech(n)` / `GetMech(-n)` read position and speed, and the
  controller opens and closes its switches. `VpxMechs` does this on the
  game thread with PinMAME's mech model (src/wpc/mech.h: 60 updates a
  second, acceleration, circular / stop / reverse, non-linear), so
  Terminator 2's gun (coil 11, home 33, mark 32) moves. Dirty Harry's
  table moves its gun in its own script and needs none of it.
- **Modulated outputs.** A table with `UseVPMModSol` makes core.vbs set
  `Controller.SolMask(2)` and divide every value by 255. The plugin answers
  as PinMAME does: mode 1 reports solenoids as 0/255, mode 2 also lamps as
  0/255 and GI levels 0-8 as 0-255. Without it such a table (Terminator 2,
  `UseVPMModSol = 2`) never sees a coil switch on.
- **Flippers.** On a machine the io-boards fire flippers, slings and jets.
  In VPX the table's physics fires slings and jets, and a WPC table flips
  its flippers itself: with `UseSolenoids = 2`, `WPC.VBS`'s fast flips
  (`vpmFlips`) follow the buttons while the game-on solenoid 31 is on.
  Trinity's `emGame.gameOnCoil` is 31, so the plugin needs no flipper
  emulation. For tilt it reports 31 off while GameCore holds its tilt
  inhibit, and the flippers die as they do on the machine.
- Ball search is left to the table. VPX balls do not get stuck the way real
  ones do.

### 4. Display and media

- `DmdCanvas` → CTLPI display source (luminance, 128x32). VPX's DMD, B2S and
  Serum plugins consume it.
- **AltSound and PUP** (done, checking in VPX). While the game runs, the
  plugin publishes a ControllerDef `PMPI_GAMEID_PREFIX + <the ROM the table
  asked for>`, as `MediaPluginHost` does with `provideController`, and
  answers `PMPI_GET_MACHINE_STATE` with the side-load file's
  `altsoundHardware` (libpinmame answers only while it emulates). VPX's
  AltSound and PUP plugins bind to it unchanged and find their packs beside
  the table: `pinmame/altsound/<rom>` and `pupvideos/<rom>` (Trinity's
  `tools/vpx.sh` links them). From the game thread, through
  `RunOnMainThread`:
  - `ppuc.soundCommand` → `PMPI_EVT_ON_AUDIO_CMD`, split into the ROM's
    bytes by `AltSoundCommand` (a pair is queued whole, never split)
  - `ppuc.pupTrigger` → `B2S`/`OnStateChange:1` (`'F'` board effects are
    dropped: a table has no boards)
  - the table's own `B2SSetData` → `B2S`/`OnStateChange:1` as an `'E'`
    event, as B2S's server sends it. controller.vbs hands the plugin out as
    `B2S.Server` too, so a table's `DOF n, state` arrives here (Road Show's
    jaw callbacks call `DOF 201`). `B2SPulseData` and the game-state calls
    (`B2SSetTilt`, `B2SSetGameOver`, ... on B2S's fixed ids 30-36) go the
    same way. With a B2S backglass hosted (below) every B2S call goes on to
    B2S's server instead, which lights the backglass and broadcasts the same
    events; the backglass-only calls (illuminations by name, scores, reels,
    LEDs, animations) are taken only then. These come on the main thread:
    `QueueMedia` calls `RunOnMainThread` outside its lock, since there it
    dispatches at once.
  - still open: Serum scenes → the scene message
- **B2S backglass** (done). VPX's B2S plugin makes its server, and with it
  the backglass and its renderer, only when a table script creates
  `B2S.Server`, and that object is this plugin while it plays a side-loaded
  game. So when `<table>.directb2s` (or `<folder name>.directb2s`) lies beside
  the table and the B2S plugin is on, `Run` creates B2S's server through the
  script class registry (`ScriptObject`, as `MediaPluginHost::EnsureB2SServer`
  does on the machine), and `Stop` releases it. At unload it is abandoned, not
  released: B2S may be gone already. The pieces:
  - **Lights.** B2S binds a light to a ROM's lamp, solenoid or GI string
    through the CTLPI state sources of the controller that names the ROM
    (`pinmame::<rom>`), which is this plugin. It publishes three: lamps 1-255
    (`PMPI_GROUP_LAMP`), solenoids 1-64 and GI strings 0-7, numbered as the
    table's `Controller.Lamp`, `.Solenoid` and `.GIString`. They are floats,
    GI as its level / 8, read from any thread through the controller's
    locked getters. On the machine `MediaPluginHost` publishes the same three
    for a ROM-less game (see `docs/STACK.md`, `MediaPluginHost`).
  - **Scores.** The game's facts reach B2S's score displays: every 50 ms on
    the main thread, a changed score goes to `B2SSetScorePlayer` (capped at
    B2S's int) and the credits to `B2SSetCredits`. A game without a scoreboard
    publishes its facts too, into a feed only the plugin reads
    (`ScriptGameRuntime::Options::factsFeed`; the rules do not see it).
  - **The table's calls** go on to the server (above).
  - **Windows.** See "Scoreboard" below: the plugin draws the B2S itself, so
    where it goes beside the scoreboard and PUP is the plugin's to decide.
- Sound effects, music and speech → `AudioMixer` → a CTLPI audio source.
  Flite links statically. eSpeak-ng is optional.
- **Scoreboard** (done, with PUP's videos). A game folder with
  `scoreboard/scoreboard.yaml` shows its scoreboard on VPX's Backglass
  window, through the ancillary renderer `PPUC_Scoreboard`
  (`VPXPI_MSG_GET_AUX_RENDERER`). The pieces:
  - `VpxGameController` loads the layout at `Run` and owns the
    `scoreboard::Feed`. A broken layout is logged and the game plays
    without it, as in ppuc-pinmame.
  - `ScriptGameRuntime` takes the feed (`Options::scoreboardFeed`): the
    rules' `ppuc.scoreboardSet` and `ppuc.scoreboardCallout` go there, and
    `Tick` publishes GameCore's facts every 20 ms of game time
    (`runtime/ScoreboardFacts`, the same facts ppuc-pinmame publishes).
  - `ScoreboardPainter` draws the unchanged `scoreboard::Board` with SDL3's
    software renderer into a plain `SDL_Surface` of the layout's size
    (1920x1080), with no window, on a thread of its own. It draws only
    when the feed changed or a callout moves (then at about 60 frames a
    second), so neither the game's 1 kHz thread nor VPX's frames wait for
    it.
  - The Backglass renderer uploads a new picture when there is one
    (`UpdateTexture`, `VPXTEXFMT_sRGBA8`) and draws it as large as fits, in
    the middle (`DrawImage`), with black bars on a screen of another shape.

  SDL3, SDL3_image and SDL3_ttf are VPX's own. The plugin is linked against
  the staged headers and libraries by their `@rpath` names, like VPX's PUP
  plugin: its rpath finds VPX's `Contents/Frameworks` both from
  `Contents/PlugIns/ppuc` and from a plugins folder elsewhere
  (`@executable_path/../Frameworks`). On Linux, `$ORIGIN/../..` is VPX's
  folder, which has SDL3 and SDL3_ttf but not SDL3_image: that one is
  copied beside the plugin (`$ORIGIN`), as PUP and FlexDMD carry theirs. Windows has no scoreboard yet (the plugin builds without
  it there, and wherever SDL3_ttf is not staged).

  **Its place, and the B2S.** The setting `ScoreboardPlace` (*Automatic*,
  *Scoreboard screen (ScoreView)*, *On the backglass*) decides. *Automatic*:
  without a B2S the Backglass window, as before; with a B2S and a place on it
  in the layout (`backglass: [x, y, w, h]` in percent of the B2S picture) over
  the B2S there; with a B2S and no place the ScoreView window, the cabinet's
  third screen, with the B2S on the Backglass window, when that window is a
  screen for the board: VPX asks the plugin to draw there and its shape is
  within 1.6 times the board's either way (a 16:9 board suits 4:3 and
  21:9). The choice is made once per game, at the first time VPX asks on
  ScoreView (or after 2 s without), and kept: VPX's in-game display
  settings put an embedded ScoreView back to `VPinballX.ini`'s size (768x192)
  over the table's own `<Table>.ini` (800x450 for Trinity), which moved the
  board to the backglass mid-game before. A cabinet whose ScoreView is a DMD strip (jsm174's:
  1360x339 under a 1024x768 backglass) or that has none gets the board on the
  backglass, over the B2S. The plugin logs its choice (`PPUC: scoreboard on
  the Backglass window (ScoreboardPlace Automatic; ScoreView 1360x339, a
  B2S)`). *On the backglass* without a place in the layout: half the
  backglass's size, at the bottom.

  The settings, in `VPinballX.ini` or a table's own `<Table>.ini`:

  ```ini
  [Plugin.PPUC]
  ScoreboardPlace = 0            ; 0 Automatic, 1 ScoreView, 2 On the backglass
  [Backglass]
  Priority.PPUC_Scoreboard = 100 ; above PUP's and B2S's renderers
  [ScoreView]
  Priority.PPUC_Scoreboard = 100
  ```
  The plugin offers `PPUC_Scoreboard` on both windows (VPX keeps a priority
  per window) while it has something to draw there. Each draws per frame
  what its place says and nothing otherwise, which leaves the window to the
  next renderer. A game with a scoreboard offers no `PPUC_DMD`: its
  scoreboard shows what a DMD would, video modes included, and a DMD in
  ScoreView while the scoreboard is on the backglass or not drawn yet showed
  a picture that is not the game's. On the Backglass window it draws
  the B2S first, as large as fits, by running B2S's own renderer
  (`RenderInto`: a copy of the render context whose `DrawImage`,
  `DrawDisplay` and `DrawSegDisplay` are moved and scaled from the surface B2S
  chose into the rectangle), and the scoreboard over it in its place. The same
  helper puts PUP's scene into the scoreboard's window, asking PUP as the
  Backglass renderer also when the scoreboard is on ScoreView (there PUP
  would draw its DMD screen). A cabinet gives `Priority.PPUC_Scoreboard` the
  top priority in `[Backglass]` and `[ScoreView]`: PUP and B2S offer
  renderers on both windows.

  To see it, VPX needs a Backglass window: `[Backglass] BackglassOutput = 2`
  draws it inside the playfield window, like an embedded ScoreView DMD
  (placed and sized in the in-game display settings). `1`, a window of its
  own, works too, but on macOS it goes behind the playfield window as soon
  as that has the focus. When another plugin (PUP, B2S) also offers a
  Backglass renderer, `[Backglass] Priority.PPUC_Scoreboard` picks (higher
  wins): give it more than `Priority.PUP`, since VPX draws the first
  renderer that draws and PUP's would take the window without the
  scoreboard. Every renderer's priority is 0 until set, and for a tie VPX
  keeps the order the plugins answered in, which is the order it found
  their folders in (`directory_iterator`, unsorted): on Linux (ext4) PUP's
  often comes first, and the window shows PUP's videos and none of the
  scoreboard. The installer (`src/vpxplugin/install/`) sets
  `Priority.PPUC_Scoreboard = 100`, VPX's highest, in `[Backglass]` and
  `[ScoreView]`.

  **The scoreboard does not show.** VPX logs to `vpinball.log` in its
  settings folder (`[Global] EnableLog`, on by default;
  `~/.local/share/VPinballX/10.9/` on Linux). The lines to send:

  ```sh
  grep -E "PPUC|Scoreboard|Service tools" vpinball.log
  ```

  with the `[Backglass]` and `[ScoreView]` sections of `VPinballX.ini`. In
  the order they come:
  - `Scoreboard: <folder>/scoreboard.yaml, 1920x1080, N fields`: the layout
    was found and read. Missing: the game folder has no `scoreboard/`.
  - `Scoreboard not loaded: ...` or `Scoreboard not shown: ...`: the layout,
    its frame or idle picture, or its font did not load; the game plays
    without it.
  - `Scoreboard: <file>: <SDL's reason>`: a picture of a field that did not
    load (said once per file); that field stays empty.
  - `Scoreboard: 1920x1080, first frame drawn in N ms`: the board draws.
  - `Scoreboard: shown on VPX's Backglass window` (or ScoreView): VPX shows
    it.
  - `Scoreboard drawn but not shown: ...` (15 s after the first frame): VPX
    did not ask the plugin to draw on either window (another renderer is
    ahead of it: the priorities above, or no such window), or asked only on
    windows that are not the scoreboard's place (`ScoreboardPlace`, logged
    as `PPUC: scoreboard on the ... window`).
  - `PPUC: PUP's videos show through the scoreboard's window`: PUP's scene
    is drawn under it.

  Checked in VPX 10.8.1 (macOS arm64) on the Dirty Harry table with
  Trinity's scoreboard, embedded: live scores, ball and player. The first
  frame takes about 0.4 s (every glyph is burnt once); after that a frame
  is about 1 ms on the painter thread (6 ms at most), and the plugin logs
  those numbers every 30 s while the board changes.

  PUP's scene videos show through the frame's window, as on the machine:
  the scoreboard renderer runs PUP's Backglass renderer first, into the
  scoreboard's rectangle (a copy of the render context whose `DrawImage`
  is moved there), and draws the scoreboard on top with its window
  transparent (`ScoreboardPainter::SetFillWindow(false)`). When PUP draws
  nothing (no pack, or not started), the idle picture fills the window.
  PUP's authored displays (`DrawDisplay`) are not moved; Trinity's pack
  has none.
- **Service tools** (done). With the coin door open, its ENTER opens PPUC's
  service menu over the scoreboard, as ppuc-pinmame opens it over the
  backbox screen (HANDBOOK.md, "The service tools"). The pieces:
  - `src/tools/`, shared with ppuc-pinmame: `ToolsPage.h` (a screen as
    rows, help and a yes/no question, and the `PageFeed` that hands one to
    another thread), `AdjustmentsTool` (the Adjustments screen: edit on a
    copy, keep on ENTER, restore the defaults after asking; no SDL, so in
    `ppuc_tests`) and `ToolsCanvas` (drawing a page, the panels, rows and
    help lines into any SDL renderer). ppuc-pinmame's own tools draw with
    the same canvas.
  - `VpxServiceTools`, on the game thread: the machine's `CoinDoorRouter`
    decides, before the game sees a switch, whether a coin door button is
    the tools'. The menu has one entry, Adjustments: VPX has no boards to
    test and its audio is VPX's. A change goes through
    `ScriptGameRuntime::OnAdjustmentChanged`, which applies it (between
    games), writes `state/adjustments.txt` and tells the rules.
  - `ScoreboardPainter` draws the page from the feed over the board, with
    UiStyle.h's fonts.

  The table sends the buttons as its ROM's switches. For a WPC table
  (`WPC.VBS`) those are keys 7, 8, 9 and 0 (Escape, Down, Up, Enter:
  switches 5 to 8) and END, which opens and closes the door (switch 22,
  closed while the door is). That is the default; another table names its
  own in the side-load file. The tools are there only with a scoreboard:
  without a screen to draw on, ENTER stays the game's. The tool sounds
  (`[Runtime] ToolSounds`) are not played in VPX.

  Checked with Trinity's game folder (`out/vpx`) through `VpxGameController`
  and `ScoreboardPainter`, outside VPX: ENTER with the door shut reaches the
  game; with it open, the menu and the Adjustments screen are drawn over the
  scoreboard, Bounty time changed with the buttons is written to
  `state/adjustments.txt`, and ESC twice gives the buttons back. Not yet
  played in VPX's own window.

### 5. The table: side-loading, no changes

Neither the table nor the game is changed. Beside the table,
`<table>.ppuc.yaml` (`src/vpxplugin/SideLoad.h`) says which game plays in
place of its ROM:

```yaml
game: '/path/to/trinity/out/vpx'   # game.yaml and rules/; relative to this file
rom: dh_lx2                       # optional: only when the table asks for it
altsoundHardware: wpcs            # optional: see "AltSound and PUP"
coinDoorButtons: 5, 6, 7, 8       # optional: escape, down, up, enter; WPC's
coinDoorClosedSwitch: 22          # optional: 0 for none; WPC's 22
switchMap: 112:11, 114:12         # optional: table switch -> game switch (a pre-Fliptronic
                                  # WPC table sends its flipper buttons as 112/114;
                                  # PinMAME hands them to the ROM as 11/12)
```

VPX loads plugins with its player, after loading the table and before
starting its script, and it rewrites the script's `CreateObject` calls for the
COM overrides set at that moment. So the plugin looks for the file when it
loads (`VPXPI_EVT_ON_GAME_START` comes after the script started, too late).

Since December 2026 VPX also goes from its frontend to a table, and from table
to table, in the same player, without loading its plugins again. No event says
so before the script starts, but VPX asks for the renderers of its windows
(`VPXPI_MSG_GET_AUX_RENDERER`) then, with the new table in place: when the
table is another one, or its session is over, the plugin looks for the file
again.

If the file is there, it sets itself as the COM override of
`VPinMAME.Controller` and of `B2S.Server`, since B2S's server binds straight
to PinMAME's class by name. When PinMAME or B2S load after it and set their
own, it claims them back on `MSGPI_EVT_ON_PLUGIN_LOADED`. The table's own
`CreateObject("VPinMAME.Controller")`, `.GameName = "dh_lx2"` and `.Run` then
start the PPUC game. A table asking for another ROM gets a script error. When
VPX goes on to another table and at unload the overrides go back to PinMAME's and
B2S's classes, or to none when their plugins are not loaded. Without the
file, nothing changes for the table.

Checked in VPX 10.8.1 (this vpinball fork, macOS arm64) with the Dirty Harry
table v2.20: the plugin claims the table, Trinity starts from the side-loaded
folder, and the table runs without a script or Lua error.

The game folder can be anywhere. Trinity's `tools/vpx.sh` builds
`out/vpx/` in its repository as links (`game.yaml`, `rules/` via
`tools/assemble.sh --link`, `scoreboard/`), so a Lua edit is what the next
table start runs.

The table folder is also how a game is distributed, and the same folder runs
on the machine: config-tool-qt writes one per variant (its
`core/project/TableFolder.h`): the table, its B2S, for a game of its own the
`.ppuc.yaml` with `game: ppuc/<name>`, the game folder under `ppuc/<name>/`
(with its `music/`), the PUP pack in `pupvideos/<rom>/` and PinMAME's files with
the AltSound pack in `pinmame/`; its *table package* export zips it.
`ppuc-pinmame --game <table folder>` (and `ppuc-menu`'s games folder) takes that
folder or zip as it is (`src/TableFolder.h`): it plays the game folder in
`ppuc/` with its `ppuc.ini` and `state/`, and takes PinMAME, PUP, AltSound and
the B2S from the table folder, where VPX finds them too. A relative `game:`
path is what makes the folder portable; an absolute one, as in a development
setup, only works on that host.

`PPUC.Controller` stays for tables written for PPUC: they create it
themselves and find their game in `<table dir>/ppuc/<game>/` or the
`GamesPath` setting.

The gun mech simulation of the Dirty Harry table (switches 76/77) is the
table's own script and keeps working. Artwork is a separate, non-code task.

### 6. Tests

- `ppuc_tests`: runtime cases (load, switch path, tick ordering) with an
  injected clock and a fake `ScriptRuntimeHost`.
- `ppuc_plugin_smoke`-style test: load `plugin-ppuc` through libvpxhost,
  create `PPUC.Controller` from the script class registry, run Trinity's
  rules, and check the flow switch → coil → `ChangedSolenoids`.

## Decisions

1. A shared runtime, extracted from `ppuc.cpp` (phase 1, done).
2. The scoreboard is part of the first milestone.
3. The game lives in `game.yaml`, apart from the wiring (done).

4. No table conversion: the plugin side-loads the game for an unchanged
   table, and the Lua runs as it does on the machine.
