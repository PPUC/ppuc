# Video modes - concept

Status: phases 1 and 2 built (2026-12-07): the `video` API with shapes,
texts, pictures, sprite sheets, additive blending and sounds, the clock, the
frames on the scoreboard (in ppuc-pinmame and in Visual Pinball X), the
buttons, the flippers held and every way a mode ends; the first mode is
Trinity's Shooting Gallery. The lockbar button, the tools and the DMD canvas
are still to come (Phases). [As built](#as-built-phases-1-and-2) lists where
the code differs from the concept below.

A *video mode* is a small game that runs on the backbox screen while the ball is held: the
player plays it with the flipper buttons, the launch button and a lockbar button, and it ends
with points for the pinball game. It takes the place of the video that a mode shows in the
scoreboard's window today (a PUP scene), and is written in Lua like the rest of a ROM-less game.

Game ideas the four buttons carry well - as mechanics, under names and looks of the game's own
(a shooting gallery, a stack of barrels, a getaway chase), not as copies of known titles:

| Mechanic | Buttons | Timing needs |
|---|---|---|
| Falling pieces, stacking | flippers move, launch turns, lockbar drops | steps of 1-10 per second |
| A snake on a grid | flippers turn left / right | 5-15 steps per second |
| A shooter against rows of targets | flippers move, launch or lockbar fire | 60 Hz for smooth motion |
| A paddle and a ball against bricks | flippers held move the paddle, launch serves | 60 Hz, swept collisions |

## What ppuc has already

- **Lua for a ROM-less game** (`src/LuaRulesEngine.cpp`, `src/LuaGameApi.cpp`): handlers
  (`ppuc.onSwitchChanged`, `ppuc.onRulesUpdate`, `ppuc.onBallEnd`, ...), scoring (`game.addScore`,
  `game.add`), sounds (`ppuc.playSound`), switches and coils held back (`ppuc.suppressSwitch`,
  `ppuc.suppressCoil`), ball search (`ppuc.holdBallSearch`), and the game kit with modes
  (`lua/kit/0140-kit-modes.lua`).
- **A Lua drawing API, for the DMD**: `dmd.clear`, `pixel`, `line`, `rect`, `fill`, `text`,
  `number`, `textWidth`, drawn in `ppuc.onDmdFrame`. That one is throttled to about 30 calls a
  second on purpose (`src/runtime/GameRulesBridge.cpp`), to match what a DMD shows.
- **The scoreboard** (`src/scoreboard/`): a layout drawn by `scoreboard::Board` into the media
  host's backglass renderer, on top of the PUP scene, scaled from the layout's size (1920x1080
  for Trinity) to the screen. The backglass renderer is SDL's default one - on a Raspberry Pi 4
  under kmsdrm the GPU (OpenGL ES) - and it is drawn at the display's refresh rate, up to 60 Hz
  (`src/MediaPluginHost.cpp`). Values cross from the machine thread to the drawing thread through
  `scoreboard::Feed`, which never makes the machine side wait for the drawing.
- **Board flippers** are switched on and off by the host (`BoardFlipperGate`,
  `PPUC::SetFlippersEnabled`); the flipper buttons stay inputs either way.

So a video mode needs no new engine: it needs a canvas on the scoreboard, a clock of its own, the
buttons routed to it, and a state of the game around it.

## The author's side: a mode in Lua

A video mode is defined in the game's rules, like any other part of the game, so that it is
edited, checked (lua-language-server) and exported like them. Its pictures and sounds live in
the variant's media, `video/<mode>/`.

```lua
video.define("shootout", {
  size = {640, 360},          -- its own canvas, scaled into the target (below)
  images = {"saloon.png", "outlaw.png", "outlaw_hit.png", "bottle.png"},
  sounds = {"shot.wav", "glass.wav"},

  load = function(state, options)          -- once, at start
    state.score, state.time, state.x = 0, options.seconds or 30, 320
  end,

  button = function(state, name, down)     -- "left", "right", "launch", "lockbar"
    if name == "launch" and down then shoot(state) end
  end,

  update = function(state, dt)             -- fixed steps (below), dt in seconds
    state.time = state.time - dt
    if video.held("left") then state.x = state.x - 300 * dt end
    if video.held("right") then state.x = state.x + 300 * dt end
    if state.time <= 0 then video.finish(state.score) end
  end,

  draw = function(state, g)                -- once per shown frame
    g.image("saloon.png", 0, 0)
    g.image("outlaw.png", state.x, 220, {anchor = "bottom"})
    g.text(string.format("%d", state.score), 620, 12, {style = "notice", size = 28, align = "right"})
  end,
})

-- From a rule: the ball sits in the saloon kickout.
ppuc.holdBallSearch(true)
video.start("shootout", {
  seconds = 30,
  onEnd = function(result)       -- result.score, result.reason: finished, timeout, tilt, error
    game.addScore(result.score * 1000)
    ppuc.holdBallSearch(false)
    ppuc.pulseCoil(machine.saloon_kickout)
  end,
})
```

The shape follows LÖVE's (`load`, `update`, `draw`, input callbacks), so that its tutorials and
habits carry over, but it is not LÖVE's API and does not try to be: everything goes through the
graphics object `g` and the `video` table.

### API

| Call | What |
|---|---|
| `video.define(name, mode)` | a mode: `size`, `images`, `sounds`, `fonts`, `folder` (where they are, under scoreboard/video/; the name by default), `seconds`, `load`, `button`, `update`, `draw`, `finish` (cleanup) |
| `video.start(name, options)` | starts it; `options` go to `load`; `onEnd(result)` is called when it ends |
| `video.finish(score, more)` | ends it from inside, with its result; `more` (a table, optional) adds to the result, as `{won = true}` |
| `video.hasButton(button)` | whether a switch is that button: a game can leave out what a machine has no button for |
| `video.stop()` | ends it from outside (a rule, a tilt); reason `stopped` |
| `video.active()` | the running mode's name, or nil |
| `video.held(button)` | whether a button is down now |
| `video.sound(name, options)` | one of the mode's sounds, through ppuc's mixer |
| `video.random()` | a random number the simulator can repeat (`lua/sim.lua`) |

The graphics object `g`, in the mode's canvas coordinates:

| Call | What |
|---|---|
| `g.clear(color)` | the whole canvas |
| `g.rect(x, y, w, h, color)`, `g.fill(...)`, `g.line(...)`, `g.circle(x, y, r, color, filled)` | shapes |
| `g.image(name, x, y, {scale, rotation, alpha, flip, anchor, frame})` | a picture, or a frame of a sprite sheet (`{frames = {w, h}}` in `images`) |
| `g.text(text, x, y, {style, size, align, width})` | text in the scoreboard layout's styles and font |
| `g.push()`, `g.pop()`, `g.translate(x, y)`, `g.scale(s)` | a transform, for a shaking screen or a scrolling world |
| `g.blend("add")` | additive light for shots and explosions |

Colors are `"RRGGBB"` or `"RRGGBBAA"`, as elsewhere in ppuc.

## Where it is shown

- **In the scoreboard's window** (the default): the canvas is scaled into the rectangle where the
  PUP scene plays, which the layout knows (`scoreboard::PupCustomPos`). The frame, the scores and
  the signs stay around it; the scene video is paused and hidden while the mode runs.
- **Over the whole board** (`target = "board"` in the mode): for a mode that wants the screen.
- **On a game without a scoreboard**: the backglass window, or the window of its own that ppuc
  opens for tools, as the scoreboard does.
- **On the DMD** (later, see Phases): the same mode with a canvas of 128x32, drawn with the `dmd`
  API's pixels, for machines without a backbox screen.

The canvas is scaled keeping its shape, with nearest-neighbour filtering when its size divides
the target's (pixel art stays sharp) and linear otherwise.

## Timing

Three clocks, so that neither the screen nor the bus waits for Lua:

1. **Buttons as they come**: `button()` is called from the switch handling, at once - the bus
   delivers a flipper button within a few milliseconds, and a game does not wait for the next
   frame to see it.
2. **`update(state, dt)` in fixed steps** of 1/120 s on the machine thread, as many as the time
   since the last call asks for (at most 8 at once, so a stall does not snowball). Fixed steps
   keep a game the same on every machine and make the simulator repeat it exactly. A ball that
   moves fast still needs swept collisions; at 120 steps a second that is rarely needed.
3. **`draw(state, g)` once per shown frame**: the drawing thread asks for a frame at the display's
   refresh (60 Hz on the Pi's HDMI); the machine thread runs `draw`, which does not draw but
   records a *display list* (images, rectangles, texts with their positions), and hands it over
   through a feed like `scoreboard::Feed`. The drawing thread replays the newest list with the
   textures it holds. Lua never runs on the drawing thread, the drawing never waits for Lua, and
   a frame Lua is late with is shown once more rather than holding the screen.

`ppuc.onDmdFrame`'s 30 Hz limit stays as it is: it is the DMD's, not the video mode's.

Budget, per frame: `update` and `draw` together well under 4 ms on a Pi 4. The engine measures
both; a mode that goes over its budget for a second is logged with the slowest call, and one
whose Lua raises an error ends with reason `error`.

## The game around a mode

While a mode runs, ppuc:

- **holds the flippers off**: board flippers through the flipper gate (a third reason beside
  game over and ball end), host-driven flippers by not driving them; the buttons stay inputs;
- **routes the buttons** to the mode and keeps their switches from the rules
  (`suppressSwitch`), so a flipper button does not also change lanes;
- **leaves the ball where the rule put it**: holding it is the rule's job (a kickout, a lock, a
  scoop), with ball search held (`holdBallSearch`); a ball that drains anyway, or a ball search
  that fires, stops the mode (reason `stopped`) so a game cannot hang;
- **keeps the tilt**: a tilt ends the mode with reason `tilt` and no points;
- **keeps a time limit**: every mode has one (`options.seconds`, else 60 s), after which it ends
  with reason `timeout` and what it had scored;
- **pauses the scene video** and its sound lane; the mode's own sounds play through the mixer.

Every end - finished, timeout, tilt, stopped, error - calls `onEnd(result)` exactly once and
puts the flippers and switches back, so that the rule only has to release the ball.

## The buttons

| Name | Switch | Note |
|---|---|---|
| `left` | the lower left flipper button | |
| `right` | the lower right flipper button | |
| `launch` | the launch / plunger button | Trinity: the gun's trigger, `revolver_handle_trigger` (11) |
| `lockbar` | the lockbar (fire) button | new, see below |
| `start` | the start button | not for playing: optional, e.g. to skip an intro |

The switches come from the game's machine description, by role, so that a mode does not hard-code
numbers. ppuc knows the flipper buttons already (`ppuc.isButtonSwitch`); the launch and lockbar
buttons get a role in the game's settings (`game.yaml`), which config-tool-qt edits.

**The lockbar button** is a switch like any other on an input board, so io-boards needs nothing
new for it; it needs:

- a role in config-tool-qt's machine page and in the export (`game.yaml`, with the flipper
  buttons' roles beside it), and the wiring view's note where it is connected;
- ppuc reading the role and offering it to the rules as `lockbar` (outside video modes, too: a
  rule may use it for a skill shot);
- in Visual Pinball X, the cabinet's Lockbar/Fire key mapped to that switch (to be checked
  against VPX's input mapping), and on the desktop a keyboard key.

On the desktop (`--windowed`, and in VPX) the keyboard plays as well: the flipper keys arrive as
the flipper switches anyway; launch and lockbar take their VPX keys.

## Pictures, sounds, fonts

- Loaded when the mode starts: the drawing thread makes textures of the mode's `images` before
  the first frame; until then the mode's first frame is held (a short fade covers it). Nothing is
  loaded during play.
- Texts use the scoreboard's glyph cache (`scoreboard::Board`), so the layout's font and styles
  (`notice`, `danger`, ...) look the same in a mode as on the board.
- Sounds go through `ppuc.playSound`'s path; loaded at start as well.
- Files are checked by the project's checks: a mode's `images` and `sounds` that the variant's
  media do not have are errors in config-tool-qt.

## Tools

- **The simulator** (`lua/sim.lua`) runs a mode headless: buttons from a script, fixed steps, the
  result checked - the game logic tested without a screen.
- **`ppuc-scoreboard-preview --video <mode> [--buttons script] --frames folder`** draws a mode's
  frames into PNGs, as `--replay` does for a timeline, for config-tool-qt's preview and for CI.
- **config-tool-qt**: a video mode as a kind of rule with its media folder; a template for a new
  mode; the `video` and `g` API in the completion and in lua-language-server's definitions; the
  Scoreboard page's preview plays a mode with the keyboard.
- **A bench mode** (`video.bench`): N sprites moving, with frame time and the time of `update` and
  `draw` on screen. It answers the Pi 4 question first (Phases).

## The bench (phase 0)

`ppuc-video-bench` (`src/tools/VideoBench.cpp`, staged beside `ppuc-pinmame` by the platform
build scripts) draws moving, rotating sprites with alpha - a fifth of them blended additively -
in stages of 100, 500 and 2000, with the renderer the machine's backglass uses. A machine thread
steps them at 120 Hz and hands a draw list to the drawing thread, which replays the newest one:
the hand-over a video mode will use. With `--game` it draws the game's scoreboard over them and
puts them into its window. Per stage it prints the frame rate, the mean, 99th percentile and
worst frame interval, the share of late frames (over 1.5 display frames) and the drawing
thread's own time per frame; it passes when the stage of 500 reaches 98% of the display's rate
with under 1% late frames (exit status 0).

On the Raspberry Pi 4, on the machine's console (no desktop: it takes kmsdrm, as ppuc does) and
with ppuc not running:

```shell
cd ppuc
./ppuc-video-bench --game ../games/<game folder>
./ppuc-video-bench --game ../games/<game folder> --no-vsync    # paced as ppuc's backglass is today
./ppuc-video-bench --counts 500 --shot /tmp/bench.png         # and look at the frame
```

`--screen n` picks the backbox screen where there are two, `--renderer` an SDL renderer by name
(the first line says which one ran), Escape ends it.

Measured so far:

| Machine | Renderer | Display | 100 / 500 / 2000 sprites over Trinity's board | Drawing time (500) |
|---|---|---|---|---|
| Mac (Apple silicon), window 1600x900 | opengl | 75 Hz | 75 / 75 / 75 fps, 0% late | 1.4 ms |
| Raspberry Pi 4, 1920x1080 | to be measured | | | |

Until the Pi 4 is measured, the work goes on assuming it passes: the scoreboard's renderer is the
GPU there, and the Mac drew 2000 sprites in under 4 ms. Run the bench on the Pi before a game
ships a video mode; if it fails, the fallbacks are fewer sprites, a smaller canvas scaled up, or
a lower frame rate for the mode.

## As built (phases 1 and 2)

Code: `src/LuaVideoApi.cpp` (the `video` table, its clock, `g`, the
buttons), `scoreboard::VideoFrame` and the feed's video calls
(`src/scoreboard/ScoreboardModel.h`), `Board::DrawVideo`
(`src/scoreboard/Scoreboard.cpp`), `GameCore::HoldFlippers`. Tests:
`tests/test_video_modes.cpp`.

- **Buttons** are named by the rules for now, `video.buttons{left = 114,
  right = 112, launch = 11}`, any names; the roles in the game's
  settings come with the lockbar button (phase 3).
- **`video.available()`**: a mode needs the scoreboard's feed (a game with a
  `scoreboard.yaml`); without one `video.start` returns false and the rule
  goes without.
- **`video.start`** returns true when the mode runs; `onEnd(result)` is
  called later, never inside `video.start`, with `result.mode`,
  `result.reason` (`finished`, `timeout`, `stopped`, `tilt`, `error`),
  `result.score` (what `video.finish` gave, else `state.score`; 0 at a tilt
  or an error) and `result.error`. The time limit is `options.seconds`, else
  the mode's `seconds`, else 60.
- **Ends**: a tilt (`onTilt`, `onSlamTilt`) ends a mode without points; the
  ball or the game ending (`onBallEnd`, `onGameEnd`) and `video.stop()` with
  them. A mode's own error is logged and ends it (`error`); an error in
  `onEnd` is the rules' and stops them, as any handler's.
- **The flippers** are held off through `GameCore::HoldFlippers`, which sets
  the tilt's inhibit switch (`tilt.inhibitSwitch`) apart from a tilt. A ROM
  game's flippers are not held yet.
- **The scene video** is not drawn while a mode runs (ppuc-pinmame's
  backglass, `MediaPluginHost::SetSceneHidden`, and the VPX plugin skip PUP),
  but PUP goes on playing it, with its sound: ppuc cannot pause a PUP pack.
  A rule that wants the scene quiet sends the pack a trigger of its own
  (`ppuc.pupTrigger`) when it starts the mode.
- **`g`**: `clear`, `rect`, `fill`, `line`, `circle(x, y, r, color, filled)`,
  `text(text, x, y, {size, style, align})`, `image(name, x, y, {scale,
  rotation, alpha, flip, anchor, frame, tint})`, `blend("add" | "normal")`,
  `push`, `pop`, `translate`, `scale`. A text's colour is its style's (the
  layout's `styles`); lines are one pixel wide (draw thick ones as thin
  `fill`s). At most 20,000 drawings a frame.
- **Pictures** are the mode's `images`, in the game folder's
  `scoreboard/video/<mode>/` (in config-tool-qt's project: the variant's
  media `scoreboard/video/<mode>/`), PNG with alpha; their pixels are canvas
  units. An entry `{"name.png", frames = {w, h}}` is a sprite sheet of
  w x h cells, row by row; `frame = n` picks the n-th, from 1. `anchor` is
  `"topleft"` (default), `"center"` or `"bottom"` (the middle of its bottom
  edge). They are made into textures when the mode's first frame is drawn.
- **Sounds**: `video.sound(name)` plays `scoreboard/video/<mode>/<name>`
  through `ppuc.playSound`: MP3 (or WAV), one at a time, the next replacing
  it. In Visual Pinball X the plugin plays them on an audio stream of its own
  on VPX's sound device (decoded with dr_mp3 from SDL3_mixer's sources, WAV
  with SDL), beside the AltSound pack's and PUP's.
- **In Visual Pinball X** the scoreboard is a software-drawn texture that the
  plugin updates every third VPX frame, so a mode shows at about 20 frames a
  second there, though it is stepped and drawn as on the machine.
- **The clock**: `update` in steps of 1/120 s on the thread that runs the
  rules, at most 8 at once; `draw` once the screen has shown the last frame.
  A call of both over 4 ms is logged, at most every 5 s.

## Playing modes on the desktop

`ppuc-video-play <game folder> [mode]` loads a game as ppuc does - the kit
when its game.yaml asks for it, then its rules - into the rules engine
without a game core, and shows its scoreboard with a mode in its window, with
the mode's sounds. The keyboard is the buttons: Shift or the arrow keys the
flipper buttons, Space or Return launch, Up or L the lockbar; R plays the mode again, M opens the menu of the modes the rules
defined, Escape quits. `--shot file.png --after ms` saves the window and
quits. `--demo` starts the mode as a demo, which a library game that knows
how plays by itself (`kit.video.reaction`: the right buttons a human moment
after each cue, every kind of move in turn). `--record file.mp4` films the
window as shown (30 frames a second, H.264) with the sounds the mode played,
mixed in by ffmpeg, and quits when the mode ends:

```sh
ppuc-video-play <game folder> wildcat_duel --windowed 1280x720 --demo --record duel.mp4
```

config-tool-qt starts it from a variant's Scoreboard page
(*Play Video Modes*), on the variant as it is, unsaved changes too. The
engine's calls for it are `VideoModeNames`, `StartVideoMode` (and a demo),
`LastVideoResult` and `SetVideoButtons`.

## The library

A game need not write a mode: the kit add-on `video` is a library of small
games (`lua/addons/video/02xx-kit-video-*.lua`), and a game skins one – its
pictures, colours, sounds, numbers and which button does what. It is not part
of the kit ppuc ships: a game carries a copy in its folder (`addons/video/`;
config-tool-qt: the variant's *Kit add-ons*) and names it in its `game.yaml`
(lua/README.md, "Add-ons"):

```yaml
kit: true
kitAddons: [video]
```

```lua
local play = kit.video.crossing{
  name = "river_crossing", seconds = 40, lives = 3,
  controls = {left = {"left"}, right = {"right"}, forward = {"lockbar"}, shoot = {"launch"}},
  images = {backdrop = "backdrop.png", runner = {"runner.png", frames = {28, 28}}, horse = "horse.png"},
  colors = {water = "2A5A8A"},
}
play{onEnd = function(result) kit.score(result.score * 1000000, "crossing") end}
```

A picture the skin does not name is drawn as shapes in the skin's colours,
so a first skin can be colours alone. Each library file says what its skin
may set, with the defaults. So far:

| Game | What |
|---|---|
| `kit.video.gallery` | a shooting gallery: targets slide by on shelves, a sight sways up and down by itself, left/right move it, a button fires; shots and time |
| `kit.video.crossing` | across a road whose lanes carry things that knock the runner back, then a river whose lanes carry things to stand on; left/right step, a button hops forward; bandits walk on the far bank, a button shoots straight up at the one in the runner's column; rows, the far bank and bandits score; lives and time |
| `kit.video.reaction` | moves one after another, by chance or in the skin's order, each a clip (a sprite sheet played over the whole canvas, e.g. cut from film) that wants a set of buttons, in any order, within a moment after its cue frame; a feint wants none; a button too early, a wrong one or none in time is a mistake and costs a life; the clips get faster and the moment shorter; the time won ends it with the win picture, the lives gone with the lose picture. Without clips each move shows its label: a reaction test in colours |
| `kit.video.memory` | the reaction game's moves as a game of watching and repeating: a sequence by chance is shown, the player repeats it with the buttons in order; each round longer (3, 5, 7, 9); repeating the last wins; a wrong button or none in time costs a life and shows the round again |
| `kit.video.choose` | a choice before a game: the choices side by side, left/right choose, a button takes it (or the time); the chosen game starts at once and its result is the rule's |
| `kit.video.stack` | falling pieces to stack in a well: the West's set (barrel, plank, crate, revolver, hat, saddle, horseshoe; two to five cells); left/right move, a button turns, one drops; full rows empty; a goal of rows wins |
| `kit.video.ride` | a ride down a winding canyon trail: left/right steer, a button jumps small things, one shoots the bandits riding up; big things, bandits and the walls cost a life; the distance and the bandits score; lasting the time wins |
| `kit.video.bricks` | a ball against a wall of bricks (bottles, crates, sacks): left/right move the paddle (a wagon), a button serves; the paddle's edge sets the angle; bricks may take several hits; the wall cleared wins |
| `kit.video.snake` | a rattlesnake crawling on its own: left/right turn it to its own left or right; eggs make it grow and faster; rocks, the edge and its body cost a life; a length wins |
| `kit.video.maze` | a prospector in a canyon maze made by chance each game (with loops), gold in every passage, coyotes hunting: left/right turn him at the next opening, a button turns him round, one drops dynamite that stuns coyotes near it; all the gold wins |

Each has a demo that plays it (`{demo = true}`), its time limit for tools, and shapes in the skin's colours for every picture a skin does not give. The shared parts are `kit.video.action`, `held`, `hud` and `drawEnd`. A move whose buttons a machine lacks (`video.hasButton`) plays with its `without` buttons or is left out (`kit.video.usableMoves`), and the hints (`kit.video.drawHints`) are the games' common help on the screen.

Their tests run them in the real engine: `tests/test_video_library.cpp`.
Trinity skins all of them: the Wildcat Duel (Wildcat Hendricks; reaction and
memory behind a choice, clips cut from a film scene, 768x432 JPEG sheets),
the Shooting Gallery, the River Crossing and five arcade games (stack, ride,
bricks, snake, maze).

## Phases

0. **Measure on a Pi 4** (before anything else): `ppuc-video-bench` (above), drawing 100 / 500 /
   2000 moving textured sprites at 1080p over the scoreboard, with the frame times logged. Pass: 60 frames a second steady with 500 sprites. This is
   expected to pass (the scoreboard draws a frame plus a few dozen textures today and the GPU has
   far more room), but it is the one thing the concept stands on.
1. **The core**: `video.define/start/finish/stop`, the fixed-step clock, the display list and its
   feed, shapes and texts, the buttons with flippers off and switches held back, every end
   handled, the time limit. A first mode in a game (Dirty Harry Trinity) with shapes only.
2. **Pictures and sounds**: textures loaded at start, sprite sheets, transforms, additive blending,
   the mode's sounds; the scene video paused and resumed.
3. **The lockbar button** through config-tool-qt, the export and ppuc; VPX's key.
4. **Tools**: the simulator, the preview's `--video`, config-tool-qt's support.
5. **The DMD canvas**, for machines without a backbox screen.

## Open questions

- Whether the scene's own sound lane should keep playing music under a mode, or the mode brings
  its own.
- Whether a mode may run during multiball (the balls not held keep playing) - a later option; at
  first a mode needs every ball held, and refuses to start otherwise.
- High scores per mode, kept in the game's NV store (`ppuc.nvSet`), shown in the attract mode.
- How a mode's display list is recorded for `--scoreboard-record` and replays.
