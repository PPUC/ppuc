# ROM-less Games (GameCore)

`ppuc-pinmame` can run a machine with no game ROM at all. Instead of PinMAME
executing original code, a C++ game core owns players, ball flow, scoring, tilt
and attract, and the scores are rendered to a DMD. This is what makes it possible
to modernize an electro-mechanical machine with PPUC.

Select it per game:

```ini
[Game]
Engine = script
```

or on the command line with `--engine script`. The default is `pinmame`, and the
engine is never inferred from whether a ROM happens to be present — a machine
with no console that silently picked the wrong engine is a miserable thing to
debug.

## What owns what

| Concern | Owner |
|---|---|
| Player count, whose turn, ball number, game over | GameCore |
| Score storage, replay thresholds, match | GameCore |
| Tilt warnings, the tilt latch, per-player tilt state | GameCore |
| Extra-ball bookkeeping | GameCore |
| Trough occupancy, serve retry, drain debounce | GameCore |
| Flipper, slingshot and pop-bumper firing | the **boards**, via `fastFlipSwitch` |
| Coil pulse length, hold power, thermal protection | the **boards** |
| What a switch scores, bonus, attract presentation | Lua rules |

GameCore never sets a coil level or times a pulse. It requests; the board decides
how long copper is energised. That property is what keeps the machine safe when
the host is busy, delayed or gone, and it is the same contract the PinMAME path
has always had.

## The `emGame:` block

Configuration lives in an `emGame:` block in the game's `game.yaml`, beside the
machine's `io-boards.yaml`. The split is deliberate: `io-boards.yaml` is the
wiring (boards, ports, the serial line), `game.yaml` is the game, and only the
game travels to a simulator such as the VPX plugin (docs/VPX_PLUGIN.md), which
has no boards at all.

Where an `io-boards.yaml` exists, `ppuc-pinmame` cross-checks every number in
`game.yaml` against the devices it declares. A role that names a switch the
machine does not have fails at startup with the number in the message, rather
than becoming "I press start and nothing happens". Without one, the numbers are
taken as given.

A game folder from before `game.yaml` keeps the block in `io-boards.yaml`, and
that still loads. The same block in both files is refused: one place for the
game, or nobody can tell which one runs.

```yaml
emGame:
  enabled: true
  ballsPerGame: 3
  ballCount: 1              # physical balls in the machine
  maxPlayers: 4
  addPlayerThroughBall: 1   # players may join while player 1 is on ball 1
  freePlay: false
  creditsPerCoin: 1
  scoreDigits: 6            # score rolls over here, as an EM reel does

  startSwitch: 1
  coinSwitches: [2]
  serviceCreditSwitch: 6
  gameOnCoil: 10            # 0 when the machine has no game-on relay
  knockerCoil: 4

  gameOverLamp: 40
  tiltLamp: 41
  ballInPlayLamp: 42
  shootAgainLamp: 43
  matchLamp: 44

  trough:
    switches: [11]          # a single outhole and a multi-ball trough are the
    kickCoil: 1             #   same model: what matters is how many are closed
    kickPulseMs: 80
    settleMs: 400
    kickRetryMs: 1200
    kickRetries: 3

  shooterLane:
    switch: 12              # omit when the machine has no lane switch
    serveSettleMs: 500

  tilt:                     # what happens once tilted; warnings live below
    inhibitSwitch: 250      # see "Tilt" below
    inhibitBetweenBalls: false  # true: flippers dead from the drain to the next ball
    giOff: true
    endsBallOnly: true
    skipBonus: true

  replay:
    thresholds: [50000, 100000]
    awardCredit: true

  match:
    enabled: true

  names:                    # friendly names, so rules survive a rewire
    switches: { start: 1, outhole: 11, spinner: 25 }
    coils:    { outhole: 1, knocker: 4 }
    lamps:    { tilt: 41 }
```

`enabled: true` requires `startSwitch`, `trough.switches` and `trough.kickCoil`.
A machine that cannot start a game or serve a ball is a configuration error, not
a runtime surprise.

## Ball flow

```
Attract → GameStarting → BallStarting → BallInLane → BallInPlay → BallDraining
                              ↑                                        ↓
                              │                                   BallEnding
                              │                                        ↓
                              │                                   BonusCount
                              │                                        ↓
              ┌───────────────┴── extra ball ──────────────── ExtraBallCheck
              │                    (same player, same ball)            │
              └──────────────────── BallStarting ←── AdvancePlayer ←───┤
                          GameOver ← GameEnding ←──── all finished ────┘
```

**Bonus is collected at the end of every ball, including the one that awarded an
extra ball.** The order is `BallEnd → BonusCount → extra-ball check`, never the
reverse.

An extra ball replays the same ball number and keeps per-ball variables: shoot
again is a continuation of the ball, not a new one.

Trough occupancy is a **debounced count**, never a set of positions — a ball
resting between two optos makes position-derived state lie. Balls in play are
derived as `ballCount - trough`, so a ball nudged out by hand cannot desynchronise
a counter. A trough closure shorter than `settleMs` does not end the ball; that
is the one place a false positive costs the player a ball.

## Tilt warnings and ball save

These two are **not** part of `emGame:`. They live in top-level `tilt:` and
`ballSave:` blocks of `game.yaml` and work under **both** engines — giving an early-electronic
ROM warnings and a ball saver it was never written to have is much of why they
exist.

Both work the same way: by deciding whether the engine gets to see a switch at
all. A warning hit is hidden, so a ROM does not tilt on the first shove. A saved
drain is hidden and the ball is kicked back, so neither a ROM nor GameCore learns
the ball was lost.

```yaml
tilt:
  # EVERY switch that means the cabinet was moved: plumb bob, ball-roll tilt,
  # playfield tilt. A machine usually has more than one, and they all feed the
  # same warning count. A bare number is accepted where a list is expected.
  switches: [4, 5]
  # Separate in kind, not just in severity: never warned, never blanked, and it
  # ends the game rather than the ball.
  slamSwitches: [3]
  warnings: 2             # the third hit tilts
  debounceMs: 500         # one shove through the ring is one hit
  warningBlankingMs: 2000 # let the plumb settle before it can warn again
  warningLamp: 41

ballSave:
  enabled: true
  seconds: 8
  startOn: shooterLane    # troughExit | shooterLane | firstPlayfieldSwitch
  shooterLaneSwitch: 12
  drainSwitches: [11]
  kickCoil: 1
  maxSavesPerBall: 1      # 0 for unlimited within the window
  onlyOnBalls: []         # empty means every ball
  playfieldSwitches: [22, 23, 24, 25]   # only for firstPlayfieldSwitch
  lamp: 45
```

The swing filter and the blanking are shared across all tilt switches rather
than applied per switch, and deliberately so: one shove that trips both the plumb
bob and the ball-roll tilt is one warning, not two.

`warningBlankingMs` is the knob a real plumb bob needs and is deliberately
separate from `debounceMs`. The swing filter stops one shove counting as several
hits; the blanking then ignores the bob *entirely* for long enough that a
still-swinging plumb cannot burn the remaining warnings a second later.

Only the hit that actually tilts is forwarded to the engine. That is what lets a
ROM keep its own tilt handling without knowing the host counted warnings on its
behalf.

**Awarded warnings.** `PlayfieldAssist::AwardTiltWarnings(n)` grants extra
warnings to the current player for the **rest of the game**. The base allowance
resets each ball; the award does not, which is what makes it worth chasing.

**Ball save start** is configurable because not every machine has a shooter-lane
switch. `shooterLane` is the best option where one exists, since a slow plunger
does not eat the timer; it falls back to `troughExit` automatically rather than
silently never arming, which would be indistinguishable from the feature being
broken.

**Granting a save from a rule:**

```lua
ppuc.ballSave(4000)   -- four seconds, starting now
```

Works under either engine and regardless of the configured start trigger, so a
rule that has just started a mode can hand out protection with it. It extends an
active save and never shortens one. It also works when `ballSave.enabled` is
`false`, for a machine that wants no automatic saver but does want rule-driven
protection.

A tilt cancels an active save: a tilted ball is meant to be lost.

## Tilt consequences

Tilt drops **the flipper fingers and GI, and nothing else**. Every other coil —
outhole kicker, trough eject, knocker — stays live, because those are exactly what
is needed to get the balls back. A tilt that killed all high power could strand a
ball with no way to recover it.

Flippers, slingshots and pop bumpers are fired by the boards from their own switch
bitmap (`fastFlipSwitch`), with the host uninvolved. The host cannot suppress an
individual fast-flip output at runtime: `fastFlipSwitch` and `stopSwitches` are
set once during configuration, and `PPUC::SetSwitchState` only works for switches
on a board the host owns.

So tilt works like this:

1. The game YAML declares a board with `virtual: true` and puts a switch on it
   with no wiring — `inhibitSwitch: 250` in the example above.
2. libppuc sends that number to every board as `CONFIG_TOPIC_TILT_SWITCH` during
   session setup.
3. When GameCore tilts, the host asserts the switch. Every board sees it on the
   bus and inhibits its fast-flip outputs locally, so a flipper the player is
   *holding* goes dead within one board loop. The virtual board is not polled
   (`pollEvents: false`) and costs the switch round trip nothing: libppuc puts
   its state on the bus between two polls, on every change and about once a
   second (libppuc 5d078bd or later; before, a board outside the chain never
   sent it and the flippers stayed live on a tilt).
4. GI is set to 0 host-side. Scoring is discarded inside GameCore, so no rules
   file has to remember to check `tilted()`.
5. The bonus is forfeited: `BonusCount` is skipped entirely, so `onBonusCount`
   never runs and nothing is awarded. That is the usual behaviour — you lose your
   bonus when you tilt — and it is the default. `skipBonus: false` keeps the
   count-down for a machine that wants it.

The same switch can keep the flippers dead while no ball is in play:
with `inhibitBetweenBalls: true` GameCore asserts it when a ball ends (the
drain, so through the whole bonus count) and releases it when the next ball,
or a shoot-again, is served, as a WPC machine does. A tilted ball keeps it
until its tilt clears.

An extra ball earned on the tilted ball is forfeited too, unless
`extraBallSurvivesTilt: true`. That decision is made against the tilt state of
the ball that just ended, before the tilt is cleared for the next one.

Tilt clears when the trough count reaches `ballCount` — every ball home, not
merely the one that was in play. `recoverTimeoutMs` is a safety net for a
genuinely stuck ball, not the normal path.

**This requires firmware that understands `CONFIG_TOPIC_TILT_SWITCH`.** On older
firmware, tilt still suppresses scoring and darkens GI, but the flippers stay
alive. `ppuc-pinmame` logs a warning at startup when a tilt switch is configured
but no inhibit switch is declared.

## Switching fast-flip off for a mode

Tilt kills every fast-flip output. A mode can take single ones from the boards
while it runs: `ppuc.game.fastFlip(coil, false)` switches the board-local
fast-flip of a coil that has a `fastFlipSwitch` off, `true` switches it back
on, and `ppuc.game.fastFlipEnabled(coil)` says how it stands. Any other coil is
an error (checked against io-boards.yaml when there is one).

With its fast-flip off, the boards no longer fire the coil from its switch and
take the host's commands for it instead - a board flipper's too, which then
ignores its button. So a mode can

- leave the pop bumpers dead (Trinity's Collect the Bounty),
- swap the flippers: both flippers' fast-flip off, and the rules fire the right
  flipper's windings with `ppuc.setCoil` when the left button closes, and the
  other way round,
- delay them: the same, with the rules firing a flipper a moment late,
- use the buttons as plain inputs, both flippers down, in a video mode.

The boards still bound a coil the host drives: its `maxPulseTime`, hold power
and stop switches apply, so a flipper keeps its EOS. Each change drops the coil
and wants a fresh press before its switch fires it again.

GameCore turns every coil's fast-flip on again on a tilt (before asserting the
tilt switch, so the boards drop the flippers and no rule can fire one), when a
ball ends, when the game ends and in attract: a mode whose stop never ran
cannot leave the jets dead or the flippers in the rules' hands. A mode that
outlives its ball switches them off again on the next.

libppuc sends each change as io-boards `EVENT_SOURCE_FAST_FLIP`, and repeats
what is off after every session resync and about once a second. Needs
firmware 0.5.10 on the coil's board; an older board ignores it, which is
logged.

In Visual Pinball X there are no boards: the plugin answers
`Controller.FastFlip(coil)` (false while it is off), and the table's script
has to act on it - for the jets, take their bumpers' force (Trinity's
`tools/vpx_art.py` does). A flipper follows its key in the table's own script;
swapping or delaying flippers in VPX needs that script changed too.

Note also that WS2812 lamps and GI are not power-gated on the boards, while
`type: lamp` PWM outputs are. A tilt indicator should therefore be an LED lamp or
the DMD — a PWM tilt lamp goes dark exactly when you want it lit.

## High power

With `gameOnCoil` set, the host asserts it for the duration of each game. With it
set to `0`, the boards hold high power on for the whole session — which is the
simpler wiring for an EM conversion, at the cost of losing the coin-door
interlock. `ppuc-pinmame` logs which case it is in at startup, because a silently
dead playfield is the single most likely first-run failure of this feature.

On a WPC or later playfield the game-on solenoid is no winding but the boards'
own high-power gate, the machine's `gameOnSolenoid`, which has no `pwmOutput`.
`gameOnCoil` may name it all the same (`gameOnCoil: 31` on Dirty Harry): a game
without its ROM then switches high power as the ROM did.

## Service tests freeze the game

Opening a coil, lamp, GI, flasher or switch test from the PPUC tools freezes a
ROM-less game the way it freezes a ROM, and lets it go where it stood when the
test closes. Under a ROM, PinMAME stops; without one the game is several parts,
and `ppuc-pinmame` stops all of them:

- **One game clock.** GameCore, the DMD's pacing, the Lua rules, tilt warnings
  and ball save, and the interceptor's blinks all read `g_gameClock`
  (`src/PausableClock.h`), which stands still while the test is open. A mode
  timer, a ball save or a grace period is exactly as long afterwards as it was
  when the test opened, and a mode timed to a PUP film stays in step with it:
  the game time the media plugins follow (`MediaPluginHost`'s `GetGameTime`)
  stands still too, so AltSound mixes nothing and PUP's videos wait, as they
  do with VPX's game time in VPX.
- **No ticks.** `ScriptEngine::SetPaused` stops GameCore: no timer, no action,
  no event; the DMD keeps its last frame. The rules' `Update()` and the
  playfield assist are not called, and ball search and the trough watch rest.
- **Switches held back.** What the test does to the playfield -- the jet the
  coil test fires, a rollover pressed in the switch test, a drop target pushed
  down -- reaches neither the assist, nor the rules, nor GameCore, nor the media.
  When the game goes on it gets only the **net change**
  (`src/PausedSwitches.h`): a switch now in a different state than the game
  last knew, handled as if it had just happened. A jet that fired and opened
  again is no change and does not score; a drop target left down is, and counts
  once -- the game has to agree with the playfield, and a ROM's switch matrix
  reads the same new state when PinMAME runs again. Volume and tools buttons
  still go to the tools, and the switch test still shows every change.
- **The test owns the outputs.** Nothing in the game drives a coil or lamp while
  it is frozen, so the test is not overwritten. Pulses are the exception that
  keeps running: a coil's on-time is physical and stays on real time
  (`InterceptorOutputs::SetPulseClock`), so a coil firing as the game froze, and
  every pulse of the coil test, still ends on time. When the test closes it
  turns off what it lit, then `InterceptorOutputs::Reassert` puts every lamp
  back to what the game and the rules show (blinks, rule overrides, the
  engine's state) and re-drives the coils a rule holds. GI the test changed
  stays as the test left it until the game next sets it.

The same holding back applies to a ROM game: its Lua rules stop and its switches
wait too. The VPX plugin pauses the same way on `Controller.Pause`, with its own
clock (`VpxGameController::SetPaused`).

## The display

Scores go to the DMD. With no DMD scripting at all, a built-in screen shows the
score, ball and player, an attract cycle, a tilt banner, game over and match. It
is a pure function of GameCore state, so the display and the machine cannot
disagree.

The framebuffer is 4-bit greyscale, one byte per pixel, with a whole-frame tint —
every sink downstream (ZeDMD, the console DMD, the SDL virtual DMD) wants indexed
data, and RGB24 would triple the payload for a screen that is a single colour.

Frames are paced to roughly 30fps and suppressed when the content has not
changed. The game core runs on ppuc's switch thread, every 100 microseconds, so an
unpaced renderer would offer around 10,000 frames a second into libdmdutil's
128-entry ring.

## Running

```
# On a desk, no boards, no display hardware:
ppuc-pinmame --game ppuc_games/emdemo --no-serial --no-sound

# Headless, for CI:
ppuc-pinmame --game ppuc_games/emdemo --no-serial --no-sound \
             --no-display --exit-after-ms 3000

# On hardware:
ppuc-pinmame --game ppuc_games/emdemo --serial /dev/ttyUSB0
```

See [`ppuc_games/emdemo`](../../ppuc_games/emdemo/README.md) for a complete
reference machine.

### Playing on a desk

With `--no-serial` alone, nothing happens when a coil fires: the trough never
releases and a game waits for a ball that never reaches the shooter lane.
`--bench` puts a ball model in the boards' place (`src/game/BenchBalls.*`). It
sees every coil PPUC drives, from GameCore, a rule or a ROM, and answers with
the switches a machine would change, through the same path as a board's
switches (coin door, rules, engine, switch monitor):

- a **trough kick** (its rising edge) opens a trough switch and, `serveMs`
  later, closes the shooter lane switch; with a `plunger` switch, that is
  tapped `afterMs` after the ball arrives, as a player would;
- a **launch coil** sends the waiting ball onto the playfield;
- a **hole** keeps its switch closed until its coil fires, then the ball is
  back on the playfield, or in the hole it feeds (`to`);
- a **drain** (from the play script) rolls over `drainSwitches` and closes the
  next trough switch.

The trough, kick coil, shooter lane and start switch come from `emGame:`; a
`bench:` block adds the rest, or gives all of it for a ROM game:

```yaml
bench:
  launchCoils: [2, 3]                 # autoplunger, gun
  plunger: {switch: 11, afterMs: 2500}
  holes:
    - {switch: 47, coil: 14}
    - {switch: 45, coil: 5, to: 44}   # a popper feeding the gun chamber
    - {switch: 44, coil: 3}
  # balls, trough: {switches, kickCoil}, shooterLane, startSwitch,
  # serveMs (600), tapMs (80), drainSwitches: only to override emGame:
```

What the ball does on the playfield is the player's, and the player is a
script, `--bench-play car_chase.play`. Times are ms from when the engine is up,
or `+ms` after the line before:

```
1000  start
+6000 tap 61         # a sling
+4000 hole 47        # into HQ; the rules kick it out
+3600 tap 41
+400  tap 43         # a ramp: enter, then make
+3000 drain
```

`press`/`release` hold a switch (a flipper button), `launch` is a manual
plunger, `say` prints a line into the log. The model prints what it does
(`[  4.101s] bench: ball launched`), and a step that makes no sense (a drain
with no ball out, a hole that is not in `bench.holes`) is reported, not
modelled. Add `--exit-after-ms` for a run that ends by itself.

### Sound from an AltSound pack

A ROM-less game plays an AltSound pack the same way a ROM does: rules send the
pack's sound commands with `ppuc.soundCommand(cmd)` (see
[`RULES_AND_EFFECTS.md`](RULES_AND_EFFECTS.md#altsound-commands)). The pack is
`<game>/pinmame/altsound/<Rom>/`, so `[Game] Rom` must be set, and
`[Runtime] AltSound = true` enables it. A pack recorded from a ROM needs that
ROM's sound hardware, which there is no ROM to report: `[Game]
AltSoundHardware = wpcs` for a WPC-S machine such as Dirty Harry. PPUC answers
AltSound's machine-state question with it, and splits each command into the
bytes that ROM would write.

## Lua API

A machine is fully playable from its `emGame:` block with no Lua at all. Rules
add what is specific to the machine: what a switch scores, how the bonus counts
down, what the display says.

`ppuc.game` and `ppuc.dmd` exist **only** under `engine: script`, so a rules file
shared between a ROM machine and a ROM-less one feature-tests on them:

```lua
if ppuc.game then ppuc.game.addScore(1000) end
```

They are deliberately not stubbed with no-ops under `engine: pinmame`. A silent
no-op turns a misconfigured machine into a mystery; an error names the line.

### `ppuc.game.*`

**State** — `state()`, `inGame()`, `attract()`, `players()`, `player()`,
`ball()`, `ballsPerGame()`, `score([player])`, `highScore()`, `highPlayer()`,
`tilted([player])`, `extraBalls([player])`, `credits()`, `ballsInTrough()`,
`ballsInPlay()`, `matchDigits()`.

**Awards** — `addScore(points [, player])`, `setScore`, `awardExtraBall`,
`addCredits`, `knock()`. `addScore` and `awardExtraBall` are silently ignored
while tilted or out of play, so no rule has to guard them.

**Control** — `startGame()`, `addPlayer()`, `tilt()`, `slamTilt()`, `endBall()`,
`endGame()`, `serveBall()`, `bonusDone()`, `gi([level [, string]])` (the GI
of every configured string, or of one string, 0-8; no level: the configured
on level; a string the configuration does not have is an error). GameCore
itself sets every string back to the on level when a game or ball starts,
in attract and after a tilt, so a rule that keeps a level sets it again then.
`fastFlip(coil, enabled)` and `fastFlipEnabled(coil)` (see "Switching
fast-flip off for a mode").

**Variables** — `get/set/add(name [, player])` live for the game;
`getBall/setBall/addBall(name)` are cleared at each ball start but survive an
extra ball, because shoot again continues the ball.

**Wiring** — `coil(name)`, `switch(name)`, `lamp(name)` resolve `emGame.names`,
so a rules set survives a rewire. Zero when the name is unknown.

Omitting the player argument, or passing 0, means the current player.

### `ppuc.dmd.*`

`width()`, `height()`, `color(r,g,b)`, `clear([level])`, `pixel`, `line`,
`rect(x,y,w,h,level[,filled])`, `fill`, `text(x,y,s[,opts])`,
`number(x,y,v[,opts])`, `textWidth(s[,opts])`, `formatNumber(v[,opts])`.

`opts` is a table, every key optional: `level` (0-15), `scale`, `align`
(`left`/`center`/`right`), `spacing`, `commas`, `digits`, `pad`.

Drawing happens in `ppuc.onDmdFrame()`, on top of the built-in screen, and only
on ticks that will actually push a frame — so it runs at most ~30 times a second
regardless of what the author writes. `ppuc.dmd.textWidth` exists so a script can
right-align without knowing font metrics.

### Handlers

```lua
ppuc.onAttractStart()        ppuc.onAttractEnd()
ppuc.onGameStart(players)    ppuc.onPlayerAdded(player)
ppuc.onStartRejected(reason) -- "noCredits", "tooLate", "scriptVetoed", ...
ppuc.onBallStart(player, ball)      ppuc.onBallServed(player, ball)
ppuc.onBallServeFailed(attempts)    ppuc.onBallStuck(player, ball)
ppuc.onBallEnd(player, ball)        ppuc.onBonusCount(player, ball)
ppuc.onExtraBall(player)            ppuc.onScore(player, points, total)
ppuc.onTiltWarning(player, used, remaining)
ppuc.onTilt(player, ball)           ppuc.onSlamTilt()
ppuc.onBallSaved(player, count)
ppuc.onReplay(player, threshold)    ppuc.onMatch(digits, matchedMask)
ppuc.onGameEnd(players, highPlayer, highScore)
ppuc.onCreditsChanged(credits)      ppuc.onDmdFrame()

-- Query handlers: return a boolean. Absent means allow.
function ppuc.canStartGame() return true end
function ppuc.canAddPlayer(nextPlayer) return true end
```

`onBonusCount` **must** reach `ppuc.game.bonusDone()`, or the ball waits out
`bonusTimeoutMs` and the game continues anyway — a rules bug does not brick the
machine.

`onTiltWarning` and `onBallSaved` fire under **both** engines, because tilt
warnings and ball save live in the switch path rather than in the engine.

See `ppuc_games/emdemo/rules/` for a worked example.

## Authoring in the config-tool

A ROM-less game is an ordinary `game` node with **Engine** set to *GameCore
(ROM-less)*. There is no separate content type: every sub-structure -- boards,
switches, PWM devices, LED strings, rules -- is identical to a ROM machine.

**Roles are assigned on the device, not typed as numbers on the game.** Each
switch, matrix switch and PWM device has a *Role* select listing the closed
vocabulary. That is what makes `emGame.startSwitch references switch 11, which
is not declared` impossible to produce from the UI: the exporter collects roles
while it walks the devices, so a role can only ever name a device that was
actually exported.

Multi-valued roles -- trough, coin, tilt, playfield, player-up -- are assigned to
as many devices as needed and keep device-number order.

| Where | What |
|---|---|
| Game node | Engine, balls per game, players, credits, replay thresholds, match |
| Game node | Tilt warnings, swing filter, blanking |
| Game node | Ball save enabled, seconds, start trigger, max saves per ball |
| Switch / matrix switch | Role: start, coin, service credit, trough, shooter lane, tilt, slam tilt, tilt inhibit, playfield |
| PWM device | Role: trough kick, knocker, game-on relay, and the backbox lamps |
| I/O board | **Virtual (host-owned)** for the board carrying the tilt inhibit switch |

Tilt and ball save are exported for a **PinMAME** game too, because both work
under either engine. Only the `emGame:` block is GameCore-only, and it is
emitted solely when the engine is GameCore -- so an existing ROM game exports
exactly as it did before.

Blockly gains two toolbox categories, *Game (ROM-less)* and *Display*, for the
`ppuc.game.*` and `ppuc.dmd.*` calls.

### Keeping the two sides in step

The schema lives in two repositories that cannot see each other: config-tool-qt
writes it (its `gameYaml.emGame…`, `gameYaml.tilt…` and `gameYaml.ballSave…`
fields), and `ppuc-pinmame` reads it. A key added to one and not
the other fails silently. `ppuc/tools/check-gamecore-drift.py` compares the two:

```
python3 tools/check-gamecore-drift.py --config-tool ../config-tool-qt --strict
```

It lives in `ppuc` rather than in `libppuc` because libppuc sits *below* ppuc in
the stack and knows nothing about either side of this schema — the parser is
ppuc's own source, and the exporter belongs to config-tool-qt.

ppuc CI runs it **report-only**, and deliberately so. config-tool's main branch
moves independently, so a pull request here that adds a parser key is
legitimately ahead of the exporter until that side merges; a job that failed for
it would be red through every coordinated change and ignored by the time it
mattered. Use `--strict` locally, and when closing out a change that touches
both sides.

## Current limits

- Score reels, chimes and segment displays are not driven. `PWM_TYPE_MOTOR` and
  `stopSwitches` are the right primitives when that lands.
- `emGame:` is validated by `ppuc-pinmame`, not by libppuc. config-tool still
  exports `emGame:`, `tilt:` and `ballSave:` into `io-boards.yaml`, the
  location from before `game.yaml`.
