# Rules And Effects

PPUC rules are Lua scripts loaded by `ppuc-pinmame` with:

```text
--rules <path>
```

The path is a directory containing `.lua` files. `ppuc-pinmame` loads top-level
`.lua` files in filename order.

## What Rules Can Do

Lua rules observe PinMAME and physical-machine state, then trigger extra PPUC
behavior:

- send PUP pack triggers with `ppuc.pupTrigger(...)`
- play a Serum colorization scene with `ppuc.serumScene(...)`
- play AltSound pack sounds with `ppuc.soundCommand(...)`
- trigger board-local effects with `ppuc.effectTrigger(...)`
- color the GI strings with `ppuc.setGiProgram(...)`
- speak text with `ppuc.speech(...)`
- play an audio file from the game folder with `ppuc.playSound(...)`
- delay work without blocking with `ppuc.after(...)`
- suppress or later send physical switches to PinMAME
- pulse coils and blink lamps as host-side interceptor output overrides
- define the game's adjustments for the service menu with `ppuc.defineAdjustment(...)`
- keep values across power cycles with `ppuc.nvSet(...)` / `ppuc.nvGet(...)`

In the default `pinmame` engine the original ROM still owns scoring, original
lamp logic, solenoid timing, switch matrix behavior, ball flow, and attract/game
mode. PPUC adds extra output and presentation behavior around that baseline.

With `engine: script` there is no ROM: a C++ game core owns players, ball flow,
scoring, tilt and attract instead. Rules see the same `ppuc.currentBall()`,
`ppuc.currentPlayer()` and `ppuc.attractMode()` with the same meanings — only the
thing writing them changes — so a rules file written for a ROM game keeps working.
See [`EM_GAMES.md`](EM_GAMES.md).

## Lua API

Common state helpers:

```lua
ppuc.switchState(number)
ppuc.lampState(number)
ppuc.coilState(number)
ppuc.currentBall()
ppuc.currentPlayer()
ppuc.attractMode()
```

`ppuc.attractMode()` is true while no game is in progress. Under PinMAME it
comes from the ROM's own `game_over` flag in its
[pinball-memory-maps](https://github.com/tomlogic/pinball-memory-maps) map, so a
drained ball, the bonus count and a tilt are all still part of the game. A ROM
whose map has no usable `game_over` falls back to the configured game-on
solenoid; on a Fliptronic or later WPC that is the flipper enable, which drops
between balls, so attract mode then flickers on at every drain. ppuc prints
which of the two it uses at startup (`Attract mode: ...`).

Named states, timing, and switch groups:

```lua
ppuc.setState(name)
ppuc.setState(name, durationMs)
ppuc.clearState(name)
ppuc.stateActive(name)
ppuc.onlyOnceEvery(name, durationMs)
ppuc.switchGroupState(name)
ppuc.switchGroupClosing(name)
ppuc.switchGroupOpening(name)
```

Trigger history and sequences:

```lua
ppuc.triggerHistory(id)
ppuc.triggerHistory(id, windowMs)
ppuc.triggerSequence(windowMs, id1, id2, id3)
```

Outputs and integrations:

```lua
ppuc.after(delayMs, function() ... end)
ppuc.pupTrigger(source, id, value)
ppuc.serumScene(id)
ppuc.soundCommand(cmd [, board])
ppuc.speech(text)
ppuc.playSound(file)
ppuc.scoreboardSet(name, value)
ppuc.scoreboardCallout(text | {text, spot, style, size, ms, effect, priority})
ppuc.gameVersion(name, version)   -- e.g. ("Trinity", "0.1.0"), semantic versioning
ppuc.effectTrigger(id, value)
ppuc.effectTrigger(name, value)
ppuc.suppressSwitch(number)
ppuc.sendSwitchToCpu(number, state)
ppuc.pulseCoil(number, durationMs)
ppuc.setCoil(number, on)
ppuc.setLamp(number, on)
ppuc.blinkLamp(number, onMs, offMs)
ppuc.stopBlinkLamp(number)
ppuc.ballSave(durationMs)
ppuc.setGiProgram(string, colors, effect, periodMs)
ppuc.setLampColor(number, color)
```

`ppuc.setCoil(number, true)` holds a coil on until `ppuc.setCoil(number,
false)`: a diverter, a gate, a motor. `on` may also be a number (0 = off).
Releasing ends a running `ppuc.pulseCoil` on the same coil too, and the coil
returns to what the engine wants (off under `engine: script` unless GameCore
drives it). The rule only says on and off: power, hold power and the maximum
on-time stay the coil's configuration (config-tool), which the board
enforces, so a rule that forgets to release cannot cook a coil beyond what
its configuration allows.

`ppuc.setLamp(number, true)` holds a lamp steady on, `ppuc.setLamp(number,
false)` steady off (`on` may also be a number, 0 = off), whatever the engine
wants, until the rules set it again; `ppuc.setLamp(number, nil)` hands it back
to the engine (the ROM, or GameCore under `engine: script`). Setting a lamp
ends a `ppuc.blinkLamp` on it; a blink started later wins until
`ppuc.stopBlinkLamp`, which returns the lamp to the state it was set to. The
game kit's `kit.lamps.set(n, "on")` uses it (without it, the kit made a steady
lamp of a very slow blink).

`ppuc.ballSave` works under both engines: ball save lives in the switch path
ahead of the engine, not inside it. So do `ppuc.setGiProgram`, see
[GI Colors](#gi-colors), `ppuc.setLampColor`, see [Lamp Colors](#lamp-colors),
and `ppuc.soundCommand`, see
[AltSound Commands](#altsound-commands). Under `engine: script` a further
`ppuc.game.*` and `ppuc.dmd.*` API is available; see [`EM_GAMES.md`](EM_GAMES.md).

Handlers:

```lua
function ppuc.onSwitchChanged(number, state)
end

function ppuc.onLampChanged(number, state)
end

function ppuc.onCoilChanged(number, state)
end

function ppuc.onBallChanged(ball)
end

function ppuc.onPlayerChanged(player)
end

function ppuc.onRulesUpdate()
end

function ppuc.onAdjustmentChanged(name, value)
end
```

## Adjustments, Machine Memory and the Switch Report

What a ROM keeps beside its audits, for a game whose rules are Lua. All three
live in the game folder's `state/`, on the USB stick of a cabinet, and are
written there by the main thread; nothing here ever waits for the stick.

```lua
-- Returns the value in force: the operator's, or the default.
local difficulty = ppuc.defineAdjustment{
  name = "gun_difficulty",          -- letters, digits, '_', '.', '-'
  label = "Gun difficulty",         -- what the service menu shows
  default = "Normal",
  choices = {"Easy", "Normal", "Hard"},
  about = "Hits on the gun target that light the award.",
}
ppuc.defineAdjustment{name = "ball_save_bonus", label = "Extra ball save",
                      default = 2, min = 0, max = 10, step = 1, unit = "s"}
ppuc.defineAdjustment{name = "gun_broken", label = "Gun out of order", default = false}

ppuc.adjustment("gun_difficulty")    -- "Normal", or nil for a name nobody defined
ppuc.adjustment("ball_save_seconds") -- PPUC's own adjustments read the same way

function ppuc.onAdjustmentChanged(name, value)
  -- an operator changed one in the service menu; PPUC's own included
end
```

The kind follows the default: a number (with `min`, `max`, `step`, `unit`), a
boolean, or a string, which needs `choices`. A definition that does not hold
together (a default out of range, a choice that is not offered) is a load error
naming it. The operator's value is kept by name: a game that adds, drops or
reorders adjustments keeps everything already set, and a narrower range clamps
a stored value rather than losing it. Defining the same name again, when the
rules are loaded again, keeps the value.

PPUC's own adjustments are `ball_save_seconds`, `tilt_warnings`,
`balls_per_game`, `max_players`, `free_play`, `match` and
`switch_report_games`, each only where it means something; see the handbook.
A game that defines one of these names gets PPUC's: the same setting, listed
once, and `ppuc.defineAdjustment` returns its value.

Machine memory, for what outlives a game — an extra-ball level that adjusts
itself, a champion's record:

```lua
ppuc.nvSet("eb_level", 3)            -- a number, a boolean or a string
ppuc.nvGet("eb_level")               -- 3, or nil
ppuc.nvSet("eb_level", nil)          -- forgets it
```

Set as often as you like: the values are written out at most every five
seconds outside a game, once at the end of a game, and at exit — never during
one, so no rule can make a frame wait for the stick.

The switch report lists switches that have not changed for a number of games.
Exclude the ones that may rightly sit still that long:

```lua
ppuc.excludeFromSwitchReport(5, 6, 77)  -- a coin switch, a wizard-mode target
```

The coin door and its buttons, the tilt and slam switches and the coin switches
of a ROM-less game are excluded already.

Without a game folder all of this still works, for the session: adjustments
read as their defaults and machine memory is forgotten at exit.

## The Scoreboard

A game with a `scoreboard/` folder has a scoreboard on its backbox screen (see
the handbook, section 8). It already knows the scores, ball, player, credits
and every `ppuc.game` player and ball variable. Anything else it shows comes
from the rules:

```lua
ppuc.scoreboardSet("mode", "Barroom Brawl")   -- shown where the layout says {value.mode}
ppuc.scoreboardSet("jackpot", 25000000)       -- numbers work as numbers
ppuc.scoreboardSet("mode", nil)               -- and nil takes it off
```

A callout puts a few words or a number over the scene for a moment:

```lua
ppuc.scoreboardCallout(10000000)                      -- "10,000,000", popping in
ppuc.scoreboardCallout{text = "SILVER BULLET", effect = "shake", ms = 2000, priority = 5}
ppuc.scoreboardCallout{text = "x2", spot = "low", effect = "slide"}
```

`effect` is `pop` (the default), `fade`, `slide`, `shake` or `brand` (burnt in
letter by letter, each letter flaring like a hot iron: "Player 2"); `ms` how long it
shows (1500); `spot` one of the layout's callout spots (`center`, the
window's middle, unless the layout moves it); `style` and `size` override the
spot's. Every spot shows one callout at a time, so a word in the middle and a
name under it can show together. A new callout replaces the one in its spot
unless that one has the higher `priority`, so a jackpot is not cut short by
the points of the next switch.

Both only hand over; the drawing is done elsewhere, at most once per frame.
Without a scoreboard the calls do nothing, so the same rules run on a machine
without one.

## Video Modes

Small games on the backbox screen, played with the buttons while the ball is
held, that score for the game: `docs/VIDEO_MODES.md` has the concept and the
whole API. In short:

```lua
video.buttons{left = 114, right = 112, launch = 3}   -- which switch is which button
video.define("gallery", {size = {640, 360}, load = ..., button = ..., update = ..., draw = ...})
video.start("gallery", {seconds = 20, onEnd = function(result) ... end})  -- false: no screen, or one runs
video.finish(score)   video.stop()   video.active()   video.held("left")   video.available()
video.sound("shot.mp3")   -- scoreboard/video/<mode>/shot.mp3
-- in draw(state, g): g.clear, g.fill, g.rect, g.line, g.circle, g.text, g.image, g.blend,
--                    g.push, g.pop, g.translate, g.scale
```

While a mode runs its buttons go to it, not to `onSwitchChanged`, and a
ROM-less game holds the flippers off with the tilt's inhibit switch.

## Playing Sounds

`ppuc.playSound(file)` plays an audio file once, mixed over the game's own
sound at the master `Volume`. `file` is relative to the game folder, for
example `"sounds/intro.mp3"`; an absolute path or one leaving the folder with
`..` is refused. MP3 is the format to use: it is the one SDL_mixer is built
with. One sound plays at a time, and a second call replaces one still
playing. It plays in attract mode too, where the music is off. It returns
whether the sound was asked for: `false` for a path outside the game folder or
without sound output. The file is opened and played by the main thread, not by
the rule: a rule runs on the switch thread or on PinMAME's coil thread, and
neither waits for a disk. A file that is missing or unreadable is therefore
printed a moment later rather than reported to the rule.

Once per attract mode, 10 seconds after it began:

```lua
local wasAttract = false
local pending = false

function ppuc.onRulesUpdate()
  if ppuc.attractMode() then
    if not wasAttract then
      wasAttract = true
      pending = true
      ppuc.setState("intro wait", 10000)
    end
    if pending and not ppuc.stateActive("intro wait") then
      pending = false
      ppuc.playSound("sounds/intro.mp3")
    end
  else
    wasAttract = false
    pending = false
    ppuc.clearState("intro wait")
  end
end
```

## Interceptor Rules

Interceptor behavior is part of the Lua rules engine. It lets `ppuc-pinmame`
react to physical machine events before they are forwarded to PinMAME.

```lua
function ppuc.onSwitchChanged(number, state)
  if ppuc.stateActive("ballSave") and number == 9 and state == 1 then
    ppuc.suppressSwitch(9)
    ppuc.pulseCoil(7, 120)
  end
end
```

Suppressed switches can be sent to PinMAME later:

```lua
function ppuc.onSwitchChanged(number, state)
  if number == 16 and state == 1 then
    ppuc.suppressSwitch(16)
    ppuc.after(500, function()
      ppuc.sendSwitchToCpu(16, 1)
    end)
    ppuc.after(650, function()
      ppuc.sendSwitchToCpu(16, 0)
    end)
  end
end
```

`ppuc.after(...)` schedules work on the rules update tick. It does not sleep and
does not block `ppuc-pinmame`.

See [`INTERCEPTOR.md`](INTERCEPTOR.md) for a focused interceptor reference.

## Switch Groups

Switch groups are declared in game YAML and loaded by `libppuc`:

```yaml
switchGroups:
  playfield:
    switches: [10, 11, 12, 13]
```

The `buttons` group name is reserved. It is built automatically from switches
marked with `button: true` in `switches` or `switchMatrix.switches`.

In the config-tool, switch group names are entered on the game node as one name
per line:

```text
playfield
standups
```

Switches are added to those groups with the checkboxes on each switch edit page.

## SYS11 Coil-To-GI Mapping

Some Williams System 11 games use one or more coils to control GI strings or
parts of GI. PPUC supports this with `coilGiMappings` in game YAML:

```yaml
coilGiMappings:
  - coil: 12
    gi: 1
    onBrightness: 8
    offBrightness: 0
  - coil: 12
    gi: 2
    onBrightness: 8
    offBrightness: 0
```

When PinMAME reports the mapped coil as active, `ppuc-pinmame` sets the mapped
GI string to `onBrightness`. When the coil becomes inactive, it sets the GI
string to `offBrightness`.

In the config-tool, coil/GI mappings are entered on the game node as one mapping
per line:

```text
12: 1,2 = 8/0
13: 3 = 0/8
```

The format is:

```text
coil: gi[,gi...] = onBrightness/offBrightness
```

Brightness values are clamped to the PPUC GI range `0..8`.

## AltSound Commands

```lua
ppuc.soundCommand(cmd [, board])
```

Hands sound command `cmd` to the AltSound plugin exactly as if the CPU board had
sent it to sound board `board` (default `0`). `cmd` is the number the pack's
CSV is keyed by -- on WPC DCS / WPC-S / WPC95 the 16-bit DCS command, e.g.
`0x03e6`. Returns whether the command was handed over: `false` when AltSound
is not running through the plugin host, or when the hardware generation cannot
express the number (the log says why). A command outside `0x0000..0xFFFF` or a
board outside `0..255` is a script error.

Under the `pinmame` engine the commands come on top of the ROM's own. Under
`engine: script` they are the only ones; this is how a ROM-less
reimplementation of a game plays the original sounds, by sending the commands
the ROM sends at the same moments. A custom game adds sounds as new numbers
(e.g. `0x1000` and up) with rows of their own in the pack.

**Why the hardware generation matters.** libaltsound is not given commands; it
is given the bytes the CPU board wrote to the sound board, one at a time, and
reassembles commands from them by rules that differ per generation. A DCS ROM
writes every command as two bytes, high byte first, so `ppuc.soundCommand`
splits `0x03e6` into `0x03`, `0xe6`. With a ROM, PinMAME reports the
generation. Without one, `[Game] AltSoundHardware` names it (`wpcs`, `wpcdcs`,
`wpc95`, `wpcdmd`, `s11c`, `de`, `ws`, ...); left at `none`, every command
reaches the pack whole, which plays plain commands too but skips DCS's own
volume sequences (`0x55aa` and the like), which a script may send on purpose.

Per generation:

| Generation | Accepted `cmd` | Sent as |
|---|---|---|
| `wpcdcs`, `wpcs`, `wpc95dcs`, `wpc95` | `0x0000..0xFFFF` | high byte, low byte |
| `wpcalpha2`, `wpcdmd`, `wpcfliptronic` | one byte except `0x7A`, or `0x7Axx` | one byte, or `0x7A` and the low byte |
| `wpcalpha1`, `s11`, `s11x`, `s11b2`, `s11c` | `0x00..0xFF`; a second board's `0x01xx` is its low byte with `board = 1` | one byte |
| `de`, `dedmd16/32/64` | `0x01..0xFE` | one byte |
| `ws`, `ws1`, `ws2` | `0xFC00..0xFFFF` | high byte, low byte |
| `gts80` | anything but `0` | whole |
| `none`, `by17`, `by35` | anything | whole |

**Timing against the ROM.** The ROM's bytes reach AltSound one by one through
the main loop, so a ROM's pair can be half delivered when a rule's command is
sent. A rule's pair waits until the ROM's pair is complete -- at most 100 ms,
which is how long the DCS board itself keeps a half-received command.

`DebugSoundCommands` (or `--debug-sound-commands`) logs every rule command as
`Lua sound command: board=0 hex=0x03E6`, next to the ROM's own
`PinMAME sound command` lines.

## GI Colors

On a playfield whose GI is RGB LEDs (WS2812 on the IO boards), a rule can give a
GI string another color than the one its LEDs are configured with. Custom games
use it for mode colors: while a mode runs, the GI takes its color, and with
several colored modes it cycles or cross-fades between them.

```lua
ppuc.setGiProgram(string, colors, effect, periodMs)
```

- `string`: the GI string, `1`-`5`.
- `colors`: a list of `"RRGGBB"` (a leading `#` is fine, numbers like
  `0xFF3000` too), highest priority first, or a single color. The boards hold
  four; further colors are dropped.
- `effect`: `"static"` (the default) shows the first color, `"cycle"` switches
  hard to the next color every `periodMs`, `"fade"` cross-fades to the next one
  over each `periodMs`, the last back into the first. `"default"` puts back the
  colors the LEDs are configured with.
- `periodMs`: time per color for `cycle` and `fade`, up to 65535.

Brightness is not part of it. GI dimming keeps working as before, from the ROM
or from the game, and the color follows it, through afterglow and heat-up too.

Returns `true` when the boards will show the program, `false` when they cannot:
no IO boards, or a board on firmware older than 0.5.9 (logged once at the first
call). A string number, color or effect it cannot take is an error naming the
line.

```lua
-- Car chase is red on strings 1 and 2; back to normal when it ends.
ppuc.setGiProgram(1, {"FF3000"})
ppuc.setGiProgram(2, {"FF3000"})
...
ppuc.setGiProgram(1, nil, "default")

-- Two colored modes at once.
ppuc.setGiProgram(1, {"FF3000", "0040FF"}, "fade", 2000)
```

Calling it with the color a string is configured with and `"static"` is the
same as `"default"`: that is what a game says when no colored mode runs, and the
board then restores every LED's own color, so a string with a differently
colored accent LED gets its accent back. On a string of mixed colors any of its
configured colors counts. A program the boards already show is not sent again,
so a rule may set the same program on every update.

How it works, and what it costs: the boards run the program themselves. The
host sends one 25-byte frame per change of program, not a frame per color step,
and sends it again after a bus resync. A GI string is meant to be wired as one
LED segment on one board. Every LED assigned to the string takes the color
wherever it is, since the frame goes to all boards, but a fade split across two
boards runs on two clocks and is only roughly in step.

In VPX the plugin runs the program itself, with the boards' arithmetic, on the
game clock (so a pause stops a fade). The table shows it only if its script
asks: `Controller.ChangedGIColors` gives the strings whose color changed since
the last call and `Controller.GIColor(n)` the color now, both numbered as
`GIString` (0 is string 1), as VBScript's `RGB(r, g, b)` makes a color, or `-1`
for the table's own. The plugin does not know the configured colors, so a game
that means "no mode color" should say `"default"`; a static configured color
shows as that color. Trinity's table sets its GI lights' `Color` from them
(`tools/vpx_art.py`).

## Lamp Colors

An insert lit by an RGB LED (a lamp under `ledStripes[].lamps`) can take
another color than the one its LED is configured with, for as long as a rule
wants:

```lua
ppuc.setLampColor(number, color)
```

- `number`: the lamp number, also one above 255 (a Stern SAM's LED boards).
- `color`: `"RRGGBB"` (a leading `#` is fine, a number like `0xFF0000` too).
  `nil`, `""` or no color puts back the color the LEDs are configured with, and
  so does the configured color itself.

The color is separate from the lamp's state: the ROM, the game or
`ppuc.blinkLamp` switch it on and off as before, and it blinks in its color.
The boards keep the color while the lamp is off, so set it before or after
switching the lamp on, whichever reads better.

```lua
-- Contraband: blinks white while lit...
ppuc.setLampColor(48, "FFFFFF")
ppuc.blinkLamp(48, 250, 250)
-- ...and is red or green while Collect the Bounty's selection runs.
ppuc.setLampColor(48, red and "FF0000" or "00FF00")
...
ppuc.setLampColor(48, nil)
```

Returns `true` when the boards will show it, `false` when they cannot: the lamp
has no LED of its own (one that mixes three lamps counts for none of them),
there are no IO boards, or a board runs firmware older than 0.5.11
(logged once). A lamp number or color it cannot take is an error naming the
line.

What it costs: one 15-byte frame per change of color, not per call (the same
color again sends nothing), and again after a bus resync. Changes go out one
lamp per output cycle, so even a show that recolors many inserts at once delays
the next output frame, and the switch poll behind it, by at most 0.6 ms. A
color that toggles every few hundred milliseconds is noise on the bus.

In VPX the table shows it only if its script asks: the plugin's controller
answers `Controller.ChangedLampColors` (lamp, color pairs since the last call)
and `Controller.LampColor(number)`, as VBScript's `RGB(r, g, b)` makes a color,
or `-1` for the table's own. Trinity's table sets its light's `Color` and
`ColorFull` from them (`tools/vpx_art.py`).

## Board Effect Triggers

Board-local PWM and LED effects are defined in YAML as effect targets. Lua rules
start those effects with `ppuc.effectTrigger(...)`.

```lua
function ppuc.onSwitchChanged(number, state)
  if number == 18 and state == 1 then
    ppuc.effectTrigger("jet-bumper", 1)
  end
end
```

The board effect trigger source is `F` internally. In YAML effect definitions,
use matching `trigger.source: F` plus `trigger.name` or `trigger.number` when a
simple board-side trigger is needed. For new rule-driven behavior, prefer Lua
logic and named effects.

### Triggering from lamp state

A board effect can also be triggered by a lamp rather than by a rule, with
`trigger.source: L`. No frame is sent for this. The board compares each output
frame's lamp bitmap against the previous one and raises a light event for every
bit that changed, which the effects controller matches against the triggers
configured at startup.

Two things about that matching are easy to get wrong:

- The number a trigger matches is the **logical lamp number**, the one in the
  YAML — not the bitmap position. The board translates via the mapping it was
  sent during configuration.
- The match is exact on source, number *and* value. `value: 1` fires when the
  lamp turns on and never when it turns off; a trigger that should do both
  needs two entries.

Effects are stacked per device, and for an LED strip the segment is part of
that key. Effects on different segments of one strip therefore run
independently and do not terminate or suspend each other, while two effects on
the same segment resolve by priority.
