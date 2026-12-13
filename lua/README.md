# PPUC's game kit (Lua)

The framework ROM-less PPUC games (`engine: script`) are written in: modes and
their stacking, shots, layered lamp claims with colours, GI colours per mode,
settings and adjustments, languages, machine memory, players and balls,
multiball, novice play, attract tutorials, the scoreboard and media. It is
versioned here, with the Lua API it calls (`ppuc.*`), so a kit and the ppuc
it runs on always fit. Why it looks like this: wpc-re's `ARCHITECTURE.md`
("Stacking, lamps and timers", "GI colors").

| Path | What |
|---|---|
| `kit/` | the kit, loaded in filename order before a game's own rules; `kit.yaml` its API level for add-ons |
| `addons/<name>/` | add-ons PPUC writes (below): their sources, not shipped with the kit; a game copies the one it uses |
| `sim.lua` | an offline stand-in for ppuc's Lua state: the same sandbox, a mocked `ppuc` with virtual time and a small GameCore, for tests of the kit and of games |
| `tests/test_kit.lua` | the kit's own tests |
| `test.sh` | runs them, with a Lua built from `third-party/lua-src` (the version ppuc embeds) into `lua/build` |

Generic game behaviour belongs here, not in a game: if two games would need
it, it is the kit's. What one game is about stays in that game's rules, and
concrete games played inside a mode (the video mode library) are add-ons, not
the kit. Each kit file starts with what it offers and how a game uses it.

## The files

| File | Gives the game |
|---|---|
| `0100-kit-core` | `kit.on/emit`, `kit.after`, `kit.hw` (lamps with colours, coils, switches, clock, switched-off devices), `kit.trace`, `kit.tilted()` |
| `0110-kit-settings` | `kit.settings.define{...}`, `kit.setting(name)`, `kit.settings.set`; every setting is an adjustment in ppuc's service menu |
| `0112-kit-i18n` | `kit.points(n)` with the language's separator; languages: `kit.i18n.languages{"en", "de", "it"}` defines the operator setting `language`, `kit.t{en = ..., de = ..., it = ...}` picks the text in it, `kit.language()`, event `languageChanged`; the scoreboard is told as `value.language` and translates its own layout words |
| `0115-kit-nv` | machine memory: `kit.nv.get(name, default)`, `kit.nv.set` (champions, auto-adjusted levels) |
| `0120-kit-player` | `kit.player.get/set/add/is`, `kit.ball.*`, `kit.score(points, source)` (while a `focus` mode runs only its own points and `kit.focusAllows` count), `kit.penalty` (a running mode as its source: off the mode's points too), `kit.scoreFilter` (a game's own hook) |
| `0130-kit-shots` | `kit.shots.define(name, {switches, group, lockMs, lamps, after, afterMs})` (`after`: a switch that must close first, a ramp's entrance), `kit.onShot(name, fn)` |
| `0140-kit-modes` | `kit.mode{name, priority, group, pauses, stops, persistent, focus, keepOverBallEnd, holdBalls, consumeShots, color, giStrings, config, tutorial, scoreboard}`, `mode:onShot/onSwitch/onBallStart`, `self:after/countdown/lamp/emit/stop`, countdowns with `left/add/set`, `kit.configure`, `kit.modes.start/stop/running/inGroup/focused/pause/resume/holdBalls`; `self.points` (what kit.score credited to the mode, not `kit.score(points, mode, {total = false})`, in "stopped" and "modeStopped"); must-complete modes: `mustComplete, whenTimeUp, save, blocks`, `onTimeUp/onResume/onSuspend`, `kit.modes.pending/pendingList/blockedBy/abandon` |
| `0145-kit-media` | sounds, speech, videos and effects by mode event (`media = {started = ..., award = ...}`), named shared entries, priorities; `kit.media.mute(on)` and `kit.media.command(n)` for a mode with its own music |
| `0147-kit-scoreboard` | the running mode's name for the scoreboard (`{value.mode}`, or `{value.mode_RRGGBB}` in the mode's colour with `kit.scoreboard.coloredModes`); `kit.scoreboard.set(name, value)`, `kit.scoreboard.value(name)`, event `scoreboardValue`; callouts over the scene: `kit.scoreboard.callout(spec)`, `kit.scoreboard.calloutScores(min)`, `skipScore`, `scoreSpots` |
| `0150-kit-lamps` | composes lamp claims: shows > normal > weak, highest priority wins, `share` alternates on clear inserts (`machine.insert`); `kit.lamps.show`, `kit.lamps.blackout` |
| `0155-kit-gi` | GI brightness levels and effects with priorities (`kit.gi.setLevel/effect/stop/override/release`); GI strings take the colour of the running mode(s) – one colour, or one per string (`color = {[1] = ..., [2] = ...}`) – top / cycle / fade between stacked colours (`ppuc.setGiProgram`); `kit.gi.preview(name)` for a mode shown but not running |
| `0160-kit-multiball` | `kit.multiball(ballsInPlay, saveSeconds)`, holding the next ball (interim, until ppuc does it) |
| `0165-kit-shooter` | the shooter lane with an autoplunger: `kit.shooter.config{lane, launchButton, flipperButton, plunger, lockMs, isPlayfieldSwitch, beforeLaunch}`, `kit.shooter.launch()`; flipper and timed plunger, a saved or tilted ball launched by itself, events `launch`, `playfieldStarted` |
| `0170-kit-novice` | optional novice play: the choice at the start (left/right flipper), a game clock that runs while the ball is out, a drained ball served again, time-up behaviour from the settings |
| `0180-kit-tutorials` | mode tutorials in attract: `tutorial = {title, text, shots, lamps, alternate, colors}` on a mode, text on the DMD (`ppuc.dmd`), shot and mode lamps flash; a game's own pages first (`kit.tutorials.pages`, e.g. a high-score table); `kit.tutorials.config{startDelayMs, durationMs, gapMs, perRound, restMs, nextButton, previousButton, order}`, `.play(name)`, `.restart()`, events `tutorial.show/end` |
| `0183-kit-highscores` | a WPC high-score table: `kit.highScores.config{defaults, previousButton, nextButton, selectButtons}`; initials at the game end, the table leading the attract tutorials, `high_score_reset` in the service menu; records beside it, `kit.highScores.record{name, title, unit or points, defaults, value}` |
| `0184-kit-buyin` | the buy-in extra ball: `kit.buyIn.config{button, enabledSetting, countSetting, offerS, saveS, armBallSave, texts = {price}}`; offered after a player's last ball (`kit.bonusDone`) |
| `0185-kit-tilt` | a tilt gives every ball back: `kit.tilt.devices{[switch] = kick}`, `kit.tilt.eject(switch)` |
| `0187-kit-lines` | what a mode is about on the scoreboard's lines: tutorials in attract, a running mode's instructions kept up (pages, the player and ball line beside), the score for a moment when it changes: `kit.lines.config{partChars, row1Chars, pageMs, scoreMs, values}` |
| `0190-kit-game` | owns the `ppuc.on*` handlers; `gameStart`, `ballStart`, `ballEnd`, `bonusCount`, `switchClosed` … events; `kit.canStartGame`, `kit.startChecks`; `kit.bonusDone()` ends a game's bonus count, `kit.beforeNextBall` hooks first |

## Add-ons

An add-on is a folder of Lua files on the kit's API that a game carries
with it and loads after the kit: games inside a mode, a pack of effects, a
feature of one family of machines. ppuc and the VPX plugin ship the kit
alone; an add-on is copied into each game that uses it, so it travels with
the game folder, the table package and the project, and a VPX player gets
it with the table. Anyone may write one.

    <game>/
      game.yaml          kit: true
                         kitAddons: [video]      the add-ons, in load order
      addons/video/      the add-on, as copied
        addon.yaml
        0200-kit-video.lua ...
      rules/

ppuc loads the kit, then each add-on of `kitAddons` from the game folder's
`addons/<name>/` (its `.lua` files in filename order), then the rules, and
logs each (`kit add-on video 1.0.0 (PPUC, GPL-3.0-only) from ...`). It
refuses to load the game, with a message, when an add-on is not in the game
folder, has no `addon.yaml`, names another add-on, or needs a newer kit
than the one it found; and for `kitAddons` without `kit: true`.

config-tool-qt keeps a project's add-ons in `project/addons/<name>/`: a
variant's *Kit add-ons* adds one from a folder or a zip, updates or removes
it (`ppuc-config addon`), and every save and export copies it into the game
folders of the variants that name it.

### Writing an add-on

```yaml
# addon.yaml
name: video                 # the folder's name: letters, digits, '-', '_'
version: 1.0.0              # semantic version, raised with every release
title: Video mode games
description: ...
author: PPUC
license: GPL-3.0-only       # an SPDX identifier; LICENSE beside it for the text
url: https://...
requires:
  kit: 1                    # the lowest kit API level (lua/kit/kit.yaml) it needs
```

- Lua only, in ppuc's sandbox (`base`, `table`, `string`, `math`), loaded
  as one state with the kit and the rules: put what it offers under one
  table of its own (`kit.video`), and touch no other add-on's.
- Its files load in filename order after the kit (0100-0199): number them
  from 0200, below a game's rules (0400 and up by convention).
- Each file starts with what it offers and how a game uses it, as the
  kit's do; a `README.md` beside the manifest is shipped with it.
- `requires.kit` is the kit's API level (`kit.yaml`); it rises only when
  the kit changes in a way an add-on can break on, not with additions.
- Tests run it the way games do: `sim.lua` with the kit and the add-on's
  files in front of a test's rules, or in ppuc's engine (as
  `tests/test_video_library.cpp` does for `video`).

### PPUC's add-ons

| Add-on | Gives the game |
|---|---|
| `video` | a library of small games for video modes (docs/VIDEO_MODES.md), skinned by a game: `kit.video.<game>{name, ...skin}` defines the mode and returns `play{onEnd}`; pictures the skin does not name are drawn as shapes in its colours; without video modes (the simulator) `play` returns false. The games: `gallery` (a shooting gallery), `crossing` (a road and a river), `reaction` (moves played as clips that want buttons in a moment after their cue; `ending`, `mark`), `memory` (the reaction game's moves to watch and repeat), `choose` (a choice of games before a video mode), `stack` (falling pieces), `ride` (a canyon trail), `bricks` (a ball against a wall), `snake`, `maze`. Their defaults are Western; a skin changes them. Tests: `tests/test_video_library.cpp` |

A mode, complete (from wpc-re's Dirty Harry, `games/dh_lx2/lua/original/modes/car_chase.lua`):

```lua
local CarChase = kit.mode{name = "car_chase", priority = 200, config = {
  time = 20, start_award = 10000000,
  shots = {"left_ramp", "left_loop", "right_loop"},
  values = {10000000, 20000000, 40000000, 50000000},
}}
local V = CarChase.config

function CarChase:onStart()
  self.shots, self.total = 0, V.start_award
  kit.score(V.start_award, self)
  self:lamp(machine.lamp.car_chase, "blink")
  self:countdown(V.time, rules.mode_second_ms, function() self:stop("timeout") end)
end

CarChase:onShot(V.shots, function(self, shot)
  self.shots = self.shots + 1
  local value = V.values[self.shots]
  self.total = self.total + value
  kit.score(value, self)
  if self.shots < #V.values then
    self:emit("award", {shot = shot, value = value, count = self.shots})
  else
    self:emit("completed", {shot = shot, value = value, total = self.total})
    self:stop("completed")
  end
end)
```

## A game on the kit

A game says `kit: true` in its `game.yaml`. ppuc then loads the kit's files
first, then the game's rules folder (`machine.lua`, settings, modes, ...),
both in filename order; the game folder carries only its own rules. A rules
file with a kit file's name is left out, so a folder assembled the old way
(the kit copied in) loads the kit once. ppuc logs where it took the kit from
(`game kit from ...`). It looks, first found:

1. the environment's `PPUC_KIT`;
2. `lua/kit` beside the ppuc executable or the VPX plugin (the platform
   builds copy it into `ppuc/lua/kit`, the plugin build into
   `plugins/ppuc/lua/kit`);
3. `../share/ppuc/lua/kit` from there (an installed ppuc);
4. the source tree ppuc was built from (`lua/kit`), for a build run in place.

Without `kit: true` ppuc loads the rules folder alone, as before. The
add-ons a game names (`kitAddons`) load from its folder between the kit and
the rules.

A game's offline tests assemble the kit in front of its rules and use
`sim.lua`: Trinity's `tools/assemble.sh` (`--no-kit` for game folders ppuc
loads; it adds the project's add-ons the variant names), wpc-re's
`tools/lua/assemble.sh`; both take `PPUC_KIT` for another kit.

## Constraints from ppuc

One Lua state, only `base`, `table`, `string`, `math`; top-level files of one
folder in filename order. Not in ppuc's Lua API yet (the kit falls back and
logs once): `ppuc.setLamp` (a slow blink stands in), `ppuc.millis` (the
heartbeat clock), `ppuc.showSlide/hideSlide` (tutorials reach only the DMD and
the scoreboard). Ball devices and multiball belong in ppuc as well.

## Tests

```sh
lua/test.sh
```

Needs a ppuc build first (it stages the Lua sources). Games test their own
rules with the same simulator: Trinity's `tools/test.sh`, wpc-re's
`tools/lua/test.sh`.
