# PPUC - Pinball Power-Up Controllers

The *Pinball Power-Up Controllers* are a set of hard- and software designed to repair and enhance the capabilities of
classic pinball machines of the 80s and 90s and to drive the hardware of home brew pinball machines.
The project is in ongoing development. Visit the [PPUC Page](http://ppuc.org) for further information.
This directory contains the PinMAME related parts, mainly the building blocks to emulate a pinball CPU that drives
PPUC I/O boards.

## The hardware

Schematics, PCB files and a description of each board are in its own repository:

| Board | What it is for |
|---|---|
| [IO_16_8_1](https://github.com/PPUC/Hardware_IO_16_8_1) | 16 inputs, 8 high-power outputs: switches, coils, flashers, motors |
| [IO_16x8_matrix](https://github.com/PPUC/Hardware_IO_16x8_matrix) | the switch matrix of an original playfield: 8 strobes, 16 returns |
| [Out_8x10](https://github.com/PPUC/Hardware_Out_8x10) | the lamp matrix of an original playfield, fitted with LEDs: 8 columns, 10 rows |
| [Opto_16](https://github.com/PPUC/Hardware_Opto_16) | 16 optos |

Every board also has an output for a WS2812 LED string. IO_16x8_matrix and Out_8x10 have not been
tested in a machine yet. The boards' firmware is in [io-boards](https://github.com/PPUC/io-boards).

## Motivation

We want to enable people to be creative and to modernize old pinball machines using today's technology. Our goal is to
establish an open and affordable platform for that. Ideally people will publish their game-specific PPUs so others could
leverage and potentially improve them. We want to see a growing library of so-called *Pinball Power-Ups* (PPUs) and a
vital homebrew pinball community.

## Play a PPUC table in Visual Pinball X

A PPUC game written for a table plays in [Visual Pinball X](https://github.com/vpinball/vpinball)
through PPUC's VPX plugin. You need no ROM and nothing of PPUC's hardware.

**What you need**

- Visual Pinball X 10.9 or newer, started once and quit, so it has made its settings folder.
- The plugin, from the [releases](https://github.com/PPUC/ppuc/releases): the zip whose name
  starts with `ppuc-vpx-plugin`, for your computer:
  - `…-macos-arm64.zip`: a Mac with Apple silicon (M1 and later)
  - `…-win-x64.zip`: Windows, 64 bit (`…-win-x86.zip` for a 32 bit Visual Pinball X)
  - `…-linux-x64.zip`: Linux on a PC

  The `ppuc-<version>-…` zips are for running a real machine; a player does not need them.
- The table: its `.vpx` with the PPUC game beside it (a `ppuc` folder), as the game's author
  publishes it.

**Installing the plugin**

Unzip the plugin and run the installer beside its `ppuc` folder:

- **macOS:** double-click `install.command`. The first time, macOS refuses a file from the
  internet that is not from the App Store: right-click it, choose **Open**, and **Open** again.
- **Windows:** double-click `install.bat`. If Windows warns about it, choose **More info**, then
  **Run anyway**.
- **Linux:** `sh install.sh` in a terminal.

The installer puts the plugin into the `plugins` folder of VPX's settings folder and switches it
on in that folder's `VPinballX.ini`, together with VPX's own PUP and AltSound plugins, which PPUC
games use. Quit Visual Pinball X before. The previous settings are kept as `VPinballX.ini.bak`.
VPX itself is not changed.

The PPUC Config Tool does the same: `Run -> Install PPUC Plugin Into Visual Pinball X...`.

**Playing**

Unzip the table where you keep your tables, open its `.vpx` in Visual Pinball X and play. The
game runs inside VPX: its rules, its sounds and videos, and its scoreboard.

**Updating and removing.** A new plugin is installed the same way and replaces the old one. To
remove it, delete the `ppuc` folder in the settings folder's `plugins`
(`~/Library/Application Support/VPinballX/10.9/plugins` on macOS,
`%APPDATA%\VPinballX\10.9\plugins` on Windows, `~/.local/share/VPinballX/10.9/plugins` on Linux).

**In a browser.** Visual Pinball X also runs in a web browser, but its web version loads no
plugins: PPUC plays there only in a VPX built with it. The release's `ppuc-vpx-web-<version>.zip`
is that VPX.

- Unzip it and serve the folder from your computer: in a terminal in that folder,
  `python3 -m http.server 8000`, then open `http://localhost:8000/vpinball.html` in Chrome or
  Edge. The page reloads itself once at the first start; that is VPX's service worker switching
  on what it needs for threads. Opening `vpinball.html` as a file does not work.
- Click **Open table folder** and pick the table's folder: the `.vpx` with its `ppuc` folder and
  the rest the author publishes beside it.
- Or click **Open table file** and pick the table as a `.zip` of that folder.
- PPUC, B2S, PUP and AltSound are on. `Enable = 0` under `[Plugin.PPUC]` in **Edit settings
  (VPinballX.ini)** switches PPUC off.
- Chrome and Edge save high scores and settings back into the table folder; other browsers keep
  them only until the page is closed.

More for players is in the [handbook](HANDBOOK.md#in-visual-pinball-x), more about the plugin in
[docs/VPX_PLUGIN.md](docs/VPX_PLUGIN.md).

## Run a machine on Linux: the AppImage

For a Linux computer that drives a machine, a release has PPUC as one file:
`PPUC-<version>-x86_64.AppImage` for a PC, `PPUC-<version>-aarch64.AppImage` for a
Raspberry Pi 4 or 5 with a 64-bit OS. It holds ppuc-pinmame, ppuc-bus, ppuc-menu,
ppuc-backbox, the board simulator and the board firmware of the same build, and runs on
any distribution with glibc 2.35 or newer (Ubuntu 22.04, Debian 12, Raspberry Pi OS
Bookworm, Fedora 36 and later).

```shell
chmod +x PPUC-*-x86_64.AppImage
./PPUC-*-x86_64.AppImage --game /path/to/games/t2      # ppuc-pinmame
./PPUC-*-x86_64.AppImage bus -s /dev/ttyUSB0 scan      # the boards on the bus
./PPUC-*-x86_64.AppImage help                          # every command
```

The first argument picks the program; without one it is ppuc-pinmame:

| Command | Program |
|---|---|
| *(none)* or `pinmame` | ppuc-pinmame, the game |
| `bus` | ppuc-bus: scan the boards, update their firmware, bench |
| `menu` | ppuc-menu, the game launcher |
| `backbox` | ppuc-backbox, the backbox display client |
| `io-sim` | ppuc-io-sim, the board simulator |
| `video-play`, `video-bench`, `scoreboard-preview` | the tools of the same name |
| `firmware-path` | prints the folder of the bundled board firmware |
| `help` | lists these commands |

- **Every option works.** Everything after the command goes to the program
  unchanged, so all [Command Line Options](#command-line-options) apply:
  `./PPUC-*-x86_64.AppImage --help` is ppuc-pinmame's help,
  `./PPUC-*-x86_64.AppImage bus --help` ppuc-bus's. The game folder's
  `ppuc.ini` is read as always.
- **Links named after a program** start that program, so the AppImage can stand
  in for the separate binaries:

  ```shell
  ln -s ~/Apps/PPUC-0.3.0-x86_64.AppImage ~/bin/ppuc-pinmame
  ln -s ~/Apps/PPUC-0.3.0-x86_64.AppImage ~/bin/ppuc-bus
  ppuc-bus -s /dev/ttyUSB0 scan
  ```

- **Board firmware:** ppuc-pinmame and ppuc-bus take the bundled `firmware/`
  unless `--firmware-path` (`FirmwarePath`) names another folder. A snapshot of
  the same firmware version only goes onto the boards with
  `AllowDevFirmwareUpdate`.
- **Serial port:** the user needs to be in the `dialout` group
  (`sudo usermod -aG dialout $USER`, then log in again).
- **Without FUSE** (containers, some minimal systems): add
  `--appimage-extract-and-run`, or set `APPIMAGE_EXTRACT_AND_RUN=1`.
- **Updating** is replacing the file. Game folders and their `ppuc.ini` live
  outside it.

Installing, updating and flashing the boards' firmware with it: [handbook, section
1](HANDBOOK.md#ppuc-on-linux-the-appimage). Built by `platforms/linux/appimage/build.sh`
from a Linux build's `ppuc/` folder.

## Licences

The code in this directory and all sub-directories is licenced under GPLv3, except if a different license is mentioned
in a file's header or in a sub-directory. Be aware of the fact that your own enhancements of ppuc need to be licenced
under a compatible licence.

The libraries, plugins, data and board firmware a release package contains are under their own
licenses. [`THIRD-PARTY-NOTICES.md`](THIRD-PARTY-NOTICES.md) lists each of them with its
revision, license, copyright notices and license text, and every package ships it beside
`LICENSE`.

PPUC uses
* [libppuc](https://github.com/PPUC/libppuc) for host-side IO board communication
* [libpinmame](https://github.com/vpinball/pinmame) for ROM emulation
* [libdmdutil](https://github.com/vpinball/libdmdutil), [libsdldmd](https://github.com/PPUC/libsdldmd), SDL3, and SDL_image for DMD/backglass rendering
* VPX media plugins from [vpinball](https://github.com/vpinball/vpinball), including PUP, AltSound, and B2S support
* [libaltsound](https://github.com/vpinball/libaltsound) and FFmpeg libraries for media plugin audio/video support
* [Lua](https://www.lua.org/) for runtime rules
* [cargs](https://github.com/likle/cargs) for command-line parsing
* [yaml-cpp](https://github.com/jbeder/yaml-cpp) for IO board configuration
* [flite](https://github.com/festvox/flite) and optionally [eSpeak NG](https://github.com/espeak-ng/espeak-ng) for speech output
* Optional SDL_mixer support for background music playback

## Documentation

These components are still in an early development stage and the documentation will grow.

### Command Line Options

The preferred runtime entry point is a game folder:

```shell
ppuc-pinmame --game /path/to/games/t2
```

The game folder is the per-game runtime root. `ppuc-pinmame` derives the
standard files and media folders from that one path:

```text
games/
  t2/
    io-boards.yaml
    game.yaml          # tilt:, ballSave:, and emGame: for a ROM-less game
    ppuc.ini
    t2_l8.directb2s
    translite-on.png
    translite-off.png

    rules/
      00-base.lua
      10-callouts.lua
      20-lamps.lua

    music/
      01-theme.ogg
      02-multiball.ogg

    pup/
      pupvideos/
        t2_l8/
          ...

    pinmame/
      roms/
        t2_l8.zip
      nvram/
        t2_l8.nv
      cfg/
        t2_l8.cfg
      altsound/
        t2_l8/
          altsound.csv
          *.ogg
          *.wav
      altcolor/
        t2_l8/
          t2_l8.cROMc
          t2_l8.vni
          t2_l8.pal
          t2_l8.cRZ
```

`--game` also takes a **game package**: the config tool's project file (`flash.ppuc`) or a zipped
game folder (`flash.zip`), with `io-boards.yaml` at its top level. It is unpacked into a hidden
folder beside it (`.flash.ppuc.game/`), which is then the game folder. Unpacking again writes only
what changed and removes only what it unpacked itself, so the machine's own files there (`state/`,
PinMAME's `nvram/`) survive a new version of the package copied over the old one. The config
tool's own data in a project file (`project/`, `team/`) is left out. `ppuc-menu` lists the
packages in its games folder as games, beside the game folders.

```shell
ppuc-pinmame --game /path/to/games/flash.ppuc
```

`--game` also takes a **VPX table folder**, the folder a game is distributed in and that VPX plays
with plugin-ppuc (`docs/VPX_PLUGIN.md`), or a zip of one (`src/TableFolder.h`). config-tool-qt
writes it:

```text
dirty-harry-trinity/
  Trinity.vpx, Trinity.directb2s
  Trinity.ppuc.yaml           game: ppuc/dirty-harry-trinity   rom: ...   altsoundHardware: wpcs
  ppuc/dirty-harry-trinity/   the game folder: io-boards.yaml, game.yaml, ppuc.ini, rules/, music/
  pupvideos/<rom>/            PUP pack
  pinmame/                    roms/, nvram/, altsound/<rom>/
  cache/, user/               VPX's
```

A folder with no `ppuc.ini` and no `io-boards.yaml` but a game folder in `ppuc/` is a table folder.
Its game folder is the one a `*.ppuc.yaml` names in `game:` (relative to the table folder, or a bare
name in `ppuc/`; of several yaml files the one whose `.vpx` exists), else the game folder in `ppuc/`
(a ROM variant has no yaml). Everything below that names `<game>` means that game folder, except
that the table folder takes its place for the PinMAME base (`<table>/pinmame`, so also AltSound and
AltColor), the PUP root (`<table>`, which holds `pupvideos/`) and B2S (`<Table>.directb2s` of the
`.vpx`). `altsoundHardware:` is the default of `[Game] AltSoundHardware`. `ppuc-menu` lists table
folders as games, with the card from the game folder's `ppuc.ini`. A zip of a table folder holds
the table folder as its one top folder.

With `--game`, defaults are:

* IO board config: `<game>/io-boards.yaml`
* game definition: `<game>/game.yaml` (`emGame:`, `tilt:`, `ballSave:`), when present
* runtime INI: `<game>/ppuc.ini`, when present
* Lua rules: `<game>/rules/*.lua`, when `Runtime.Rules=true`
* background music: supported audio files in `<game>/music/`, in filename order
* in-game translite: `<game>/translite-on.*`, falling back to `<game>/translite.*`, unless B2S is enabled
* attract/off translite: `<game>/translite-off.*`, falling back to `<game>/translite-attract.*`, unless B2S is enabled
* PinMAME base: `<game>/pinmame`
* PUP root: `<game>/pup`; packs are under `<game>/pup/pupvideos/<rom>`
* AltSound: `<game>/pinmame/altsound/<rom>`
* AltColor: `<game>/pinmame/altcolor`
* B2S: `<game>/<rom>.directb2s`, falling back to `<game>/<folder-name>.directb2s`

Dedicated command-line options override values from the game folder and INI.

* --game path
    * path to a game folder containing `io-boards.yaml`, `ppuc.ini`, rules, PUP, and PinMAME assets,
      to a VPX table folder holding one, or to a game package (see above)
    * the game's folders say where everything is: `io-boards.yaml`, `pinmame/`, `rules/`, `music/`,
      `translite-on.*`/`translite-off.*`, `pup/`, `pinmame/altsound/<rom>/`; there are no options or
      `ppuc.ini` keys for their paths
* -c path
    * use this IO board config file instead of the game's `io-boards.yaml`, for one run
    * a diagnostic override, for trying a changed board mapping without touching the game
    * optional
* --ini-file path
    * path to a ppuc runtime ini file
    * optional
    * values from dedicated command line options override values from the ini file at runtime
* -r rom name
    * run this ROM instead of the game's `[Game] Rom`, for one run
    * a diagnostic override, e.g. to look at another ROM's display (see `AGENTS.md`)
    * optional
* -s serial device
    * use this serial device instead of `serialPort` in `io-boards.yaml`, for one run
    * a diagnostic override, for a bench with the boards on another port
    * optional
* -d
    * enable debug mode, overwrites *debug* setting in config file
    * optional
* --debug-effects
    * enable effect trigger debug output
    * optional
* -u
    * enable legacy Serum/AltColor colorization
    * optional
* --altcolor
    * enable AltColor DMD colorization
    * optional
* -t VALUE
    * Serum timeout in milliseconds to ignore unknown frames
    * optional
* -p VALUE
    * Serum ignore number of unknown frames
    * optional
* --no-display
    * do not open or search for any DMD, and show no scoreboard window
    * for headless runs: a desk, CI, a `--bench` script
    * optional
* --scoreboard-record file
    * write everything the scoreboard is fed (scores, players, ball, variables, rule values, callouts) to a timeline, one change per line
    * `ppuc-scoreboard-preview --replay file --frames dir` draws it frame by frame
    * with `--no-display` the board is fed but not shown
    * optional
* --bench
    * no boards: a ball model answers the coils, so a game runs on a desk (implies `--no-serial`)
    * a trough kick rolls a ball into the shooter lane, a launch coil sends it onto the playfield, a hole's coil kicks its ball out
    * needs an `emGame:` block in `game.yaml` or a `bench:` block in `io-boards.yaml`, see [docs/EM_GAMES.md](docs/EM_GAMES.md#playing-on-a-desk)
    * optional
* --bench-play file
    * with `--bench` (implied): a script of what the player does, `start`, `tap`, `press`, `release`, `hole`, `launch`, `drain`, one step per line
    * starts once the engine is up
    * optional
* --rules path
    * path to one Lua rules file or a directory containing Lua rule files
    * loaded instead of the game's `rules/` directory, for one run: a diagnostic override, for
      trying one rule on its own (the Time Warp cold-start test uses it)
    * optional
* --pup
    * enable PUP media playback through the plugin host
    * optional
* --b2s
    * enable B2S backglass rendering through the plugin host
    * optional
* --scorbit
    * load Scorbit's plugin from the plugin folder, which hands the ROM, the game's memory and the DMD
      to the Scorbit VPX Helper on the same computer for score tracking (`[Runtime] Scorbit`)
    * optional
* --altsound
    * enable AltSound through the plugin host
    * optional
* --altsound-hardware VALUE
    * the sound hardware AltSound reads a ROM-less game's sound commands by: `wpcdcs`, `wpcs`, `wpc95`, `wpcdmd`, `s11c`, `de`, `ws`, `none`, ... or a PinMAME `GEN_*` number
    * only for `--engine script`; with a ROM, PinMAME reports the hardware and the value is ignored
    * default: `none`, every command reaches the pack whole
    * optional; INI `[Game] AltSoundHardware`
* --switch-refresh-idle-ms VALUE
    * re-read all IO board switches after this many milliseconds without non-button switch updates
    * default: `15000`
    * always active; the value must be greater than zero
* --switch-min-hold-ms VALUE
    * keep every switch state sent to the ROM for at least this many milliseconds before the next change of that switch follows
    * the first edge is never delayed; only a reversal that comes back sooner is held, so a glancing hit on a standup target lasts long enough for the ROM to accept it
    * keep it below half the period of the fastest switch (a spinner), or its turns merge
    * default: `10`, sized for WPC; `0` turns it off; the `script` engine uses `0` unless the option is given
    * optional
* --no-time-fence
    * let PinMAME run one video frame (~16 ms) at a time instead of advancing in step with the host every millisecond
    * for comparison only: in frame steps the ROM misses short switch closures and reacts late
    * optional
* --ball-search
    * enable host-side ball search for coils marked `ballSearch: true` in `io-boards.yaml`
    * optional and disabled by default because newer ROMs often implement their own ball search
* --ball-search-delay-ms VALUE
    * first ball-search delay after no non-button switch activity while the game is running
    * default: `15000`
* --ball-search-round-delay-ms VALUE
    * delay between complete ball-search rounds
    * default: `5000`
* --speech-backend value
    * speech backend to use: `auto`, `flite`, `espeak-ng`
    * optional
* --speech-voice value
    * speech voice name, mainly for `espeak-ng`
    * optional
* --speech-rate value
    * speech rate in words per minute, mainly for `espeak-ng`
    * optional
* --speech-pitch value
    * speech pitch `0-100`, mainly for `espeak-ng`
    * optional
* -i
    * render display in console
    * optional
* -h
    * help

An example runtime ini file is available at `examples/ppuc-pinmame.ini`.

### Runtime INI

The game folder should normally contain a full `ppuc.ini`. It is not a minimal
replacement config; it is the normal runtime configuration file scoped to one
game.

The ROM is declared in `[Game]`:

```ini
[Game]
Rom = t2_l8
```

Common media options live in `[Runtime]`:

```ini
[Runtime]
Rules = true
PUP = true
PUPSound = true
B2S = true
B2SSegmentAngleDegrees = 9.0
B2SSegmentGlow = 1.4
B2SSegmentSmoothing = true
AltSound = true
AltColor = true
```

`PUPSound = false` (or `--no-pup-sound`) plays the PUP pack silent and leaves the ROM's sound
and an AltSound pack as they are.

`Rules` is a boolean. When it is true and `--game` is used, the rules loader
scans `<game>/rules/*.lua` in filename order. `AltColor` is the user-facing DMD
colorization enable switch. `SerumTimeout` and `SerumSkipFrames` remain
available for Serum-specific tuning only.

A colorization's speaker lights reach a PPUCDMD with the frames, as a trailer
of the SPI transfer, so they need no setting of their own. Without ZeDMD-SPI
they are not sent.

LED strings of the game on the PPUC/CPU (`cpuLedStripes` in `io-boards.yaml`)
use the same SPI, also with `[ZeDMD-SPI] Enabled = 0`. `Width` and `Height`
there must match the firmware. It has to be the one with speaker lights (`_sl`
in its file name), 6.1.5 or newer.

### Game Folder Media

PUP packs live under `<game>/pup/pupvideos/<rom>/`. The `pupvideos` directory is
part of the required PUP folder structure.

Background music files live under `<game>/music/` and are loaded in filename
order. Supported extensions are `.mp3`, `.ogg`, `.wav`, `.flac`, `.opus`, and
`.m4a`.

Translite images live at the game-folder root:

```text
translite-on.png
translite-off.png
```

`translite-on.*` is shown during gameplay. `translite-off.*` is shown in
attract/off mode. The fallback names are `translite.*` and
`translite-attract.*`. When `--b2s` or `Runtime.B2S=true` is used, these
game-folder translite defaults are ignored so the B2S plugin owns the
backglass.

AltSound lives under `<game>/pinmame/altsound/<rom>/`.

A ROM-less game (`Engine = script`) plays an AltSound pack too: Lua rules send
it the ROM's sound commands with `ppuc.soundCommand(cmd)`. The pack is found by
`[Game] Rom` like any other media, so `Rom` must be set. Because there is no ROM
to say how commands are built, `[Game] AltSoundHardware` names the generation
the pack was recorded from, e.g. `wpcs` for Dirty Harry:

```ini
[Game]
Rom = dh_lx2
Engine = script
AltSoundHardware = wpcs

[Runtime]
AltSound = true
Rules = true
```

A custom game adds sounds as new command numbers (e.g. `0x1000` and up) with
rows of their own in the pack's CSV.

AltColor files live under `<game>/pinmame/altcolor/<rom>/`, for example:

```text
pinmame/altcolor/t2_l8/t2_l8.cROMc
pinmame/altcolor/t2_l8/t2_l8.vni
pinmame/altcolor/t2_l8/t2_l8.pal
pinmame/altcolor/t2_l8/t2_l8.cRZ
```

B2S files live at the game-folder root. `--b2s` loads the modern `B2S` plugin,
not the packaged `B2SLegacy` plugin. Lookup is case-insensitive and checks:

```text
<game>/<rom>.directb2s
<game>/<folder-name>.directb2s
```

### Reading The Boards' Built-in LED

Each IO board has one built-in LED, and it is often the fastest way to tell what
a board is doing when `ppuc-pinmame` reports nothing useful. The firmware drives
it; this is how to read it from the other side of the machine.

| Pattern | Meaning |
|---|---|
| 1 s on, 100 ms off | Powered, waiting for a host. Normal before `ppuc-pinmame` starts |
| Flicker, irregular | Configuration frames arriving for *this* board |
| 200 ms steps over 1 s | Configured and running |
| 100 ms toggle | Frames arriving corrupt |
| Solid on, steady | Transport recovered after an error - or, if it never blinked, a hung board |
| Two quick pulses, then dark | A firmware image is being staged over RS485 |

Two of these are worth knowing precisely.

The **configuration flicker** is driven by the frames themselves rather than a
timer, so it only appears on the board being addressed. If a board never
flickers while the others do, it is not receiving its configuration - which is a
different fault from one that configures and then goes quiet.

**Solid on is ambiguous by history, not by design.** It is the normal state
after a transport error clears. But a board whose main loop has stopped also
sits lit, because nothing is left running to change the LED. If a board is
solid on and never blinked through the states above, treat it as hung rather
than idle. Firmware 0.3.0 and later reboot themselves after five seconds in
that condition, so a board that stays lit indefinitely on current firmware is
not coming back on its own and wants its power cycled.

Older firmware blinked a boot-stage pulse count on power-up - up to nine fast
blinks. That is gone; see the io-boards README for why.

### Switch Refresh And Ball Search

`ppuc-pinmame` always runs a switch-refresh safety net. If no non-button switch
update arrives for `Runtime.SwitchRefreshIdleMs`, the host sends a v2 switch
refresh command. IO boards re-read their switch inputs, restart their local
switch readers, and return full switch bitmaps through the normal switch chain.
The normal runtime output/switch-poll cadence is controlled by
`Runtime.OutputFrameIntervalMs` or `--output-frame-interval-ms`; the default is
`4`. By default that is the quiet time after each switch chain, so a cycle is
4 ms plus the output frame plus the chain (about 7.5 ms with five boards).
`Runtime.OutputFrameFixedRate = true` or `--output-frame-fixed-rate` makes it
the period instead, the chain inside it, never less than
`Runtime.OutputFrameMinGapUs` (`--output-frame-min-gap-us`, default 500) of
quiet after the chain. That is transport tuning: measure the cabinet's bus with
it on and off first (`docs/BUS_MEASUREMENT.md`).

Switches can be marked as cabinet/player buttons in `io-boards.yaml`:

```yaml
switches:
  -
    description: 'LEFT FLIPPER BUTTON'
    number: 63
    board: 1
    port: 17
    debounce: 3
    debounceMode: fastFlip
    button: true
```

Button switch activity does not postpone switch refresh or ball search. A held
button does suppress ball search, so a player can hold a ball on a raised
flipper without the host firing search coils.

### Health snapshots

A pinball machine is switched off rather than shut down, so what ppuc would
report at exit - the bus health, recent unexpected conditions, and every
board's stats and diagnostics - is written to the log while it runs, as a block
between `=== PPUC health snapshot` and `=== end of health snapshot` lines. The
log is ppuc's own output, wherever the launcher sends it; each snapshot is
flushed, and made to reach the disk: fsynced when that output is a file, and,
when it is a pipe such as zedmdos's `tee -a` into the stick's `log.txt`, by a
`sync()` a second later, once the reader has written it.

- when the coin door is opened (at most every 30 s),
- every 3 minutes in attract mode, never at game over itself, where the ROM may
  be taking initials, offering a buy-in or running its end-of-game show,
- at once when a minute brings `HealthErrorsPerMinute` bus errors or more -
  CRC errors, missed chains, resyncs, stale replies, board suspensions, write
  failures, boards that restarted - in a game or not, at most every 5 minutes.
  This one also shows "TOO MANY BUS ERRORS" on the backbox screen for
  5 seconds.

```ini
[Runtime]
HealthSnapshots = true
HealthErrorsPerMinute = 20  ; 0: never forced
```

Reading the boards holds the switch chain for a few milliseconds per board,
which is why a snapshot in a game is only taken for the coin door or a bus that
is already in trouble. The journal counts as a pipe: the same `sync()` writes
out whatever it has stored by then.

Host-side ball search is separate from switch refresh and is disabled by
default. Enable it only for older ROMs that do not perform their own ball
search:

```ini
[Runtime]
OutputFrameIntervalMs = 4
BallSearch = true
BallSearchDelayMs = 15000
BallSearchRoundDelayMs = 5000
```

Only coils marked `ballSearch: true` are fired. They are pulsed one after
another with the same short pulse style as coil test, then the host waits
`BallSearchRoundDelayMs` before starting the next round if the machine is still
quiet.

```yaml
pwmOutput:
  -
    description: 'Outhole Kicker'
    number: 7
    board: 4
    port: 3
    type: solenoid
    ballSearch: true
```

### ROM-less Games (GameCore)

`ppuc-pinmame` can drive a machine that has no game ROM at all — an
electro-mechanical machine, or a homebrew one. A C++ game core owns players, ball
flow, scoring, tilt and attract, configured by an `emGame:` block in the game's
`game.yaml`, and the scores are rendered to a DMD. `game.yaml` sits beside
`io-boards.yaml` and holds the game, not the wiring: `emGame:`, and the `tilt:`
and `ballSave:` blocks that work under either engine. A game folder from before
`game.yaml` may keep these blocks in `io-boards.yaml`; the same block in both
files is refused at startup.

Select it with `--engine script` or `[Game] Engine = script`. The default is
`pinmame`.

A machine is fully playable from configuration alone, with no Lua at all. See
[`docs/EM_GAMES.md`](docs/EM_GAMES.md) and the reference machine in
`ppuc_games/emdemo`.


### Lua Rules

Use `Runtime.Rules=true` in a game-folder INI to run Lua rules from
`<game>/rules`. Directory loading is non-recursive, loads top-level `*.lua`
files in filename order, and fails on the first load or runtime error.
`--rules <path>` loads other rules instead, for one run.
Rules are independent from `--pup`, and can also drive speech callouts,
board-local PPUC effects, and host-side interceptor behavior.

Rules define handlers on the `ppuc` namespace:

```lua
function ppuc.onSwitchChanged(number, state)
  if number == 13 and state == 1 and ppuc.lampState(42) then
    ppuc.pupTrigger("P", 100, 1)
  end

  if ppuc.stateActive("ballSave") and number == 9 and state == 1 then
    ppuc.suppressSwitch(9)
    ppuc.pulseCoil(7, 120)
  end
end

function ppuc.onLampChanged(number, state)
  if number == 23 and state == 1 and not ppuc.attractMode() then
    ppuc.speech("New highscore!")
  end
end
```

When multiple rule files define the same handler, all handlers run in load
order. Rule files share one Lua state, so use `local` helper functions and
variables unless cross-file globals are intentional.

Supported handlers:
* `ppuc.onSwitchChanged(number, state)`
* `ppuc.onLampChanged(number, state)`
* `ppuc.onCoilChanged(number, state)`
* `ppuc.onBallChanged(ball)`
* `ppuc.onPlayerChanged(player)`
* `ppuc.onRulesUpdate()`

State helpers and handler values:
* `ppuc.switchState(number)`, `ppuc.lampState(number)`, `ppuc.coilState(number)`
* `ppuc.currentBall()`, `ppuc.currentPlayer()`, `ppuc.attractMode()`
* Changed handlers receive `number` and `state`; use `state == 1` for active/closed/on and `state == 0` for inactive/open/off.

Named states, history, and switch groups:
* `ppuc.setState(name)` and `ppuc.setState(name, durationMs)`
* `ppuc.clearState(name)` and `ppuc.stateActive(name)`
* `ppuc.triggerHistory(id)` and `ppuc.triggerHistory(id, windowMs)`
* `ppuc.triggerSequence(windowMs, id1, id2, id3)`
* `ppuc.onlyOnceEvery(name, durationMs)` returns true only once per named time window
* `ppuc.switchGroupState(name)`, `ppuc.switchGroupClosing(name)`, `ppuc.switchGroupOpening(name)`

Switch groups can be declared in `io-boards.yaml`:

```yaml
switchGroups:
  playfield:
    switches: [10, 11, 12, 13]
```

The group `buttons` is built in from switches marked `button: true` and cannot
be overridden in YAML.

Outputs and integrations:
* `ppuc.after(delayMs, function() ... end)` schedules non-blocking delayed Lua work
* `ppuc.pupTrigger(source, id, value)` drives a PUP pack; a `"D"` trigger is
  what a VPX table script sends with `B2SData`
* `ppuc.serumScene(id)` plays a scene in the Serum colorization. Separate from
  `pupTrigger`: Serum takes scenes on its own message, so a game that wants both
  a pack video and a scene asks for both. Scene ids are 50000..62000.
* `ppuc.soundCommand(cmd [, board])` sends a sound command to the AltSound
  pack as if the CPU board had sent it to sound board `board` (default 0), under
  either engine; see
  [`docs/RULES_AND_EFFECTS.md`](docs/RULES_AND_EFFECTS.md#altsound-commands)
* `ppuc.speech(text)`
* `ppuc.effectTrigger(id, value)` or `ppuc.effectTrigger(name, value)`
* `ppuc.suppressSwitch(number)`
* `ppuc.sendSwitchToCpu(number, state)`
* `ppuc.pulseCoil(number, durationMs)`
* `ppuc.setCoil(number, on)` holds a coil (diverter, gate, motor) on until
  `ppuc.setCoil(number, false)`; the board keeps applying the coil's
  configured power, hold power and maximum on-time
* `ppuc.setLamp(number, on)` holds a lamp steady on or off over the engine
  until set again; `ppuc.setLamp(number, nil)` hands it back to the engine
* `ppuc.blinkLamp(number, onMs, offMs)` and `ppuc.stopBlinkLamp(number)`
* `ppuc.setGiProgram(string, colors, effect, periodMs)` colors a GI string
  (`static`, `cycle`, `fade`, or `default` for the configured colors); the
  boards render it. Needs board firmware 0.5.9; see
  [`docs/RULES_AND_EFFECTS.md`](docs/RULES_AND_EFFECTS.md#gi-colors)

`ppuc.after(...)` does not sleep inside the PinMAME loop. It stores the callback
and runs it from the normal rules update tick after the requested delay:

```lua
function ppuc.onSwitchChanged(number, state)
  if number == 16 and state == 1 then
    ppuc.after(500, function()
      ppuc.speech("Test")
    end)
  end
end
```

A ready-to-use sample file is available at `examples/rules.lua`.
Interceptor-specific behavior is documented in [`docs/INTERCEPTOR.md`](docs/INTERCEPTOR.md).

Board effect trigger source:
* `F`
  * board-local effect trigger
  * forwarded to `libppuc` as a runtime event with source `EVENT_SOURCE_EFFECT`
  * use matching `trigger.source: F` plus `trigger.name` or `trigger.number` in the `io-boards.yaml` effect block

Speech callouts use the configured speech backend directly from Lua:

```lua
ppuc.speech("New highscore!")
```

Speech backends:
* `auto`
  * prefer `espeak-ng` when available, otherwise `flite`
* `flite`
  * lightweight default backend
* `espeak-ng`
  * second backend with broader voice/language support when staged in `third-party`
  * default voice is now a more distinct `en-us+f3`

Examples:
* `--speech-backend espeak-ng --speech-voice en-us+m3`
* `--speech-backend espeak-ng --speech-rate 210 --speech-pitch 35`
* `--speech-backend flite --speech-voice kal`

Ready-to-use samples are available at:
* `examples/rules.lua`


### Compiling

The platform build scripts stage dependencies into `third-party`. By default,
they use the pinned GitHub archive SHAs from `platforms/config.sh`, which keeps
normal user builds reproducible.

```shell
platforms/macos/arm64/build.sh
```

To build a dependency from a local checkout instead of its pinned archive, name
it. One variable per dependency, matching the convention used across the VPX
ecosystem:

```shell
LIBDMDUTIL_SOURCE_DIR=/path/to/libdmdutil platforms/macos/arm64/build.sh
```

The available variables are `LIBPPUC_SOURCE_DIR`, `LIBSDLDMD_SOURCE_DIR`,
`LIBVPXHOST_SOURCE_DIR`, `VPINBALL_SOURCE_DIR`, `IO_BOARDS_SOURCE_DIR`, `LIBDMDUTIL_SOURCE_DIR`,
`LIBZEDMD_SOURCE_DIR`, `LIBSERUM_SOURCE_DIR`, `LIBVNI_SOURCE_DIR` and
`LIBFRAMEUTIL_SOURCE_DIR`. Anything not named comes from the SHA pinned in
`platforms/config.sh`, so a normal build stays reproducible and a local build
overrides exactly what you asked for and nothing else.

There is deliberately no "use all my local checkouts" switch. PPUC had one, and
it derived every path from a single workspace root -- which stops working the
moment the repositories are not all siblings. libdmdutil, libserum and libzedmd
usually sit beside `vpinball` rather than beside `ppuc`, so that mode would
resolve some dependencies locally, leave the rest on their pins, and give no
sign that the build no longer matched `platforms/config.sh`.

#### Windows (x64)

```shell
platforms/win/x64/build.sh
```

#### Windows (x86)

```shell
platforms/win/x86/build.sh
```

#### Linux (x64)
```shell
platforms/linux/x64/build.sh
```

##### Ubuntu 23.10 Example
```shell
sudo apt install git autoconf libtool libudev-dev libpipewire-0.3-dev libwayland-dev libdecor-0-dev liburing-dev libasound2-dev libpulse-dev libaudio-dev libjack-dev libsndio-dev libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxfixes-dev libxi-dev libxss-dev libxtst-dev libxkbcommon-dev libdrm-dev libgbm-dev libgl1-mesa-dev libgles2-mesa-dev libegl1-mesa-dev libdbus-1-dev libibus-1.0-dev
git clone https://github.com/PPUC/ppuc.git
cd ppuc
platforms/linux/x64/build.sh
ppuc/ppuc-pinmame --game /path/to/games/t2 -n -i
```

### Menu launcher

`ppuc-menu` is an SDL3 selector for a machine that runs more than one game folder on the same playfield: the original ROM, a ROM-less Lua game, custom ROM builds. It uses the same speech backend options as `ppuc-pinmame`.

```shell
ppuc/ppuc-menu --games-dir /path/to/games --speech --greeting
```

`--games-dir` lists every subfolder that holds an `io-boards.yaml` and starts the chosen one as `ppuc-pinmame --game <folder>`. Each folder's `ppuc.ini` may carry a `[Menu]` section: `Title`, `Info`, `Image`, `SelectedImage` (default `translite-off.*` / `translite-on.*`), `Order`, `Hidden`, `Arguments`, and `LeftFlipperSwitch`, `RightFlipperSwitch`, `StartSwitch`.

The menu is steered from the playfield. It looks for the left flipper button, right flipper button and start button in the first game folder (by switch description, `emGame.startSwitch`, or the `[Menu]` switch keys), writes a configuration with just those switches and their boards to the system temp directory as `ppuc-menu-io-boards.yaml`, and reads them through libppuc: left and right flipper move, start launches. No output is configured, so nothing fires while the menu runs. The serial device is the source game's `serialPort` in `io-boards.yaml`, overridden by `--serial`; `--no-serial` skips the boards. If the buttons cannot be resolved or the boards do not answer, the menu logs why and runs keyboard-only. Other game folders whose buttons sit on different board inputs are reported as warnings.

With exactly one entry the menu opens no window and does not touch the boards: it starts that game directly, so a launcher can always start `ppuc-menu`. Arguments after `--` are appended to every game folder's `ppuc-pinmame` command, e.g. `ppuc-menu --games-dir /userdata/ppuc -- --plugin-dir /usr/lib/ppuc/plugins`. On POSIX the menu execs `ppuc-pinmame`, so a supervisor sees the game's exit status. `--started-file FILE` writes the command it starts there, one argument per line, so a supervisor can start the same game again without the selector — after a firmware flash or Restart in the tools (exit status 75).

The menu window is set up like `ppuc-pinmame`'s translite window: size, screen and windowed mode come from the game folders' `[Translite]` section (each value from the first folder that sets it; `--width`, `--height`, `--screen`, `--window` override), fullscreen or borderless, with the cursor hidden outside a window. Text uses SDL_ttf with the same font search, sizes and colours as the tools menu and firmware screen (`src/UiStyle.h`), scaled to the screen height, and falls back to SDL's debug font without SDL_ttf or a font. `--screenshot FILE` renders the first frame to a PNG and exits without touching the boards; `tests/integration/menu_render.sh` (ctest `ppuc_menu_render`) does that on SDL's offscreen driver and checks size and content.

`--menu-file` reads a plain-text menu with repeated `title`, `info`, `image`, `selected-image`, and either `command` or `game` (a game folder, optionally with `arguments`) fields; see `examples/menu.txt`. Both options can be combined: menu file entries come first.

```shell
ppuc/ppuc-menu \
  --menu-file examples/menu.txt \
  --logo assets/ppuc-logo.png \
  --slogan "Choose a game and press Start" \
  --speech --greeting
```

#### Linux (aarch64)
```shell
platforms/linux/aarch64/build.sh
```

#### Linux AppImage

After a Linux build, with the board firmware in `ppuc/firmware` (`PPUC_BUILD_FIRMWARE=1`,
the default where PlatformIO is installed) and the simulator in `ppuc/sim`:

```shell
platforms/linux/appimage/build.sh x64       # or aarch64
tools/test-appimage.sh PPUC-*-x86_64.AppImage
```

The AppImage is the `ppuc/` folder as it is, with `AppRun` choosing the program. Libraries the
programs need beyond the tree and a desktop's own (glibc, graphics, audio, udev, D-Bus) are
copied in from the build machine; libstdc++ goes into `compat/` and is used only where the
system's is older. The script prints the oldest glibc the result runs on: build on the oldest
distribution you want to support (CI uses Ubuntu 22.04 with GCC 13 from the toolchain PPA).

#### GNOME Autostart on Debian/Linux

After building, install a per-user GNOME/XDG autostart entry with:

```shell
platforms/linux/install-gnome-autostart.sh -- --game /path/to/games/t2 -n -i
```

This writes `~/.config/autostart/ppuc-pinmame.desktop` with absolute paths to the
generated launcher and starts `ppuc-pinmame` in a terminal window so the process
stays attached to the foreground session. Pass the same arguments you normally
use on the command line after `--`.

By default the installer prefers `gnome-terminal`, then `kgx`, then
`x-terminal-emulator`. Override that with:

```shell
platforms/linux/install-gnome-autostart.sh --terminal gnome-terminal -- --game /path/to/games/t2 -n -i
```

The installer also sets a GNOME autostart delay of 10 seconds by default so the
terminal is launched after the session settles. Override that with:

```shell
platforms/linux/install-gnome-autostart.sh --delay 15 -- --game /path/to/games/t2 -n -i
```

On GNOME, the generated launcher also tries to dismiss the Activities overview a
couple of seconds after startup so the terminal and game are shown on the normal
workspace instead of remaining visible only in the workspace selector. Disable
that behavior with `--no-dismiss-overview` if needed.

Remove the autostart entry with:

```shell
platforms/linux/uninstall-gnome-autostart.sh
```

#### MacOS (arm64)
```shell
platforms/macos/arm64/build.sh
```

#### MacOS (x64)
```shell
platforms/macos/x64/build.sh
```
