# Platforms: PinMAME's Numbers, Lamp Levels and Colors

What the vendors' systems have in common for PPUC, and where they differ. Part 1 describes what is
built. Part 2 is about lamps: LEDs that mix three lamps, lamp numbers above 255 and mixed colors for
RGB inserts. All three are built, without a change to the wire protocol.

## 1. Numbers

PPUC uses PinMAME's numbers, which are those of the VPX scripts (`WPC.vbs`, `sam.vbs`, `s6.vbs`
...). `platform` in `io-boards.yaml` names the system. libppuc `src/Platforms.h` knows the names;
config-tool-qt `core/model/Platforms.cpp` also has each platform's fixed numbers and offers them
where they are entered.

| `platform` | System | Game-on | Switch matrix | Coin door buttons (escape, down, up, enter) |
| --- | --- | --- | --- | --- |
| `WPC` | Williams/Bally WPC | 31 | column x 10 + row | 5, 6, 7, 8 |
| `SYS3` `SYS4` `SYS6` | Williams System 3, 4, 6 | 23 | (column - 1) x 8 + row | none: Advance -7, Up/Down -6 |
| `SYS7` | Williams System 7 | 25 | (column - 1) x 8 + row | as System 6 |
| `SYS11` | Williams System 11 | 23 | (column - 1) x 8 + row | as System 6 |
| `DE` | Data East | 23 | (column - 1) x 8 + row | none: Black -7, Green -6 |
| `WHITESTAR` | Sega/Stern Whitestar | 15 (48 with `sega2.vbs`) | (column - 1) x 8 + row | none: Black 0, Green -1, Red -2 |
| `SAM` | Stern SAM | 33 | (column - 1) x 8 + row | -3, -2, -1, 0 |
| `SPIKE1` | Stern SPIKE 1 | 33 | the manual's switch number | 112, 111, 110, 109 |
| `BALLY35` | Bally AS-2518 | 19 | (column - 1) x 8 + row | none: Self Test -7 |
| `BALLY6803` | Bally 6803 | 19 | (column - 1) x 8 + row | none |
| `STERN` | Stern MPU-100/200 | 19 | (column - 1) x 8 + row | none: Self Test -7 |
| `NUOVA` | Nuova Bell | 19 | (column - 1) x 8 + row | none: Self Test -7 |
| `HANKIN` | Hankin | 19 | (column - 1) x 8 + row | none: Self Test -7 |
| `GAMEPLAN` | Game Plan | 16 | (column - 1) x 8 + row | none: Self Test 26 |
| `ATARI2` | Atari Generation 2 | 16 | (column - 1) x 8 + row - 1, from 0 | none: Self Test 0 |
| `ALVING` | Alvin G. | 27 | (column - 1) x 8 + row | none: Test -7, Enter -6 |
| `SPINBALL` | Spinball | 25 (Bushido 5) | the manual's switch number, 30 to 97 | none: tests 35 to 37 |
| `TAITO` | Taito do Brasil | 18 | row x 10 + column - 1 | none: Test/Reset 40 |
| `PLAYMATIC1` | Playmatic, first generation | 17 | (column - 1) x 10 + row | none: Self Test 61 |
| `PLAYMATIC2` | Playmatic, second generation | 8 | (column - 1) x 10 + row | none: Self Test 6 |
| `PLAYMATIC4` | Playmatic, fourth generation | 1 | (column - 1) x 10 + row | none: Advance 5 and 8 |
| `ZAC1` | Zaccaria, first generation | 33, made by ppuc | (column - 1) x 8 + row - 1, from 0 | none: Diagnostics 0, Programming -2 |
| `ZAC2` | Zaccaria, second generation | 33, made by ppuc | (column - 1) x 8 + row - 1, from 0 | none: Advance 0, Return 1 |
| `INDER1` | Inder, 1979 and 1980 | 9 | (column + 2) x 10 + row - 1, from 30 | none |
| `INDER2` | Inder, from 1985 | 5 | (column + 4) x 10 + row - 1, from 50 | none: Economic Adjusts 56, Self Test 57 |
| `PEYPER` | Peyper, Sonic, Video Dens | 30 | (column - 1) x 10 + row - 1, from 0 | none |
| `MAC` | MAC | 33, made by ppuc | (column - 1) x 8 + row | none: SW1 -1, Reset RAM 7 |
| `CICPLAY` | CICPlay | 9 | (column - 1) x 8 + row | none: SW1 -1 |
| `LTD3` | LTD System III | 17 | (column - 1) x 8 + row | none |
| `GTS1` | Gottlieb System 1 | 17 | row x 10 + column - 1 | none: Test 0 |
| `GTS80` | Gottlieb System 80 | 10 | row x 10 + column - 1 | none: Test 7 |
| `GTS3` | Gottlieb System 3 | 32 | strobe x 10 + return, from 0 | none: Diagnostic -8 |
| `CAPCOM` | Capcom | 51 | column x 8 + row + 8 | none: Diagnostic 8 |

Checked in December 2026 against the VPX scripts and PinMAME's drivers (`src/wpc/*.c`), all but SAM
by reading only, not with a ROM. `SYS11` includes System 9, `BALLY35` the MPU-17, `GTS80` the
80A and 80B.

### Lamps

| Platform | Lamp number |
| --- | --- |
| `WPC` | column x 10 + row |
| `GTS80` | (column - 1) x 8 + row, from 0. 0 is the game-on relay, 1 the tilt relay |
| `GTS3` | strobe x 10 + return, both from 0 |
| `TAITO` | strobe x 10 + line (L0 to L3), both from 0, up to 153 |
| `SPIKE1` | the manual's light number |
| all others | (column - 1) x 8 + row, from 1 |

- **Lamp 0** of `GTS80`, `GTS3` and `TAITO` is a lamp. On a lamp matrix or an output of its own the board
  takes 0 for none, so libppuc gives it a free number on the bus. Elsewhere 0 is refused.
- **Bally 6803** has two halves on one matrix: 1 to 48 and 49 to 96, by the phase of the AC.

### Where a platform's games differ

- **Flipper buttons** are 82 and 84 (`GTS80` 112 and 114, `GTS3` 141 and 143, `ATARI2` 81 and 83,
  `ALVING` 114 and 116, `SPINBALL` 131 and 133, `PLAYMATIC1`, `2` and `4` 102 and 104, `ZAC1` and `ZAC2` 81 and 83,
  `INDER1` 131 and 133, `INDER2` 151 and 153, `PEYPER` 101 and 103), whatever the manual's
  matrix says. PinMAME copies them to the switches the ROM reads (`FLIP_SWNO`, `core.c`) and
  overwrites those. The scripts' 81 and 83 for the upper buttons are PinMAME's end-of-stroke bits:
  they reach no ROM.
- **Game-on exists for some ROM versions only** on `WHITESTAR` (15, `se.c`) and `CAPCOM` (51,
  `capgames.c`: `pmv112`, `pmv112r`, `abv106`, `bsv103`, `ffv104`, `bbb109`, `kpb105`), as on `SAM`.
- **`STERN`:** an MPU-100 has coins at 9 to 11 and slam tilt at 16, an MPU-200 at 1 to 3 and 8.
- **`NUOVA`** is `BALLY35` under its own name: the same MPU and the same driver (`nuova.c`, `GEN_BY35`).
  A libppuc that does not know the name takes it for `SYS11`, which works the same.
- **`HANKIN`** runs on Bally's driver with the switch returns reversed (`BY35HW_REVSW`), so tilt is 2,
  start 3, slam tilt 9 and coin 16. The CPU diagnostic button is -6 as `by35.c` reads it, not the
  -4 of `Hankin.vbs`.
- **`ATARI2`** is Superman, Hercules and Road Runner. The first generation has no game-on solenoid:
  PinMAME keeps its flippers live all the time (`core_updateSw(TRUE)`, `atari.c`).
- **`SPINBALL`:** the game-on is 25 on Mach 2, Jolly Park and Verne's World, 5 on Bushido (`spinb.c`).
- **`TAITO`** is every game of `taito.c` but the Mr. Black with a Z80 (`mrblkz80`): its game-on is 17
  and its switches count (column - 1) x 8 + row. libpinmame offers a Taito's flipper buttons as 1089
  and 1091 (`TAITO_m2sw`), which a bus number cannot name. No ROM reads them, so the board's
  flippers need nothing from it.
- **`PLAYMATIC1`** is the 1978/79 games (`gl_mPLAYMATIC1`, `1A`). `Play1.vbs`'s self test 59 is
  61 to libpinmame (`play_m2sw`).
- **`PLAYMATIC2` and `PLAYMATIC4`** have a game-on with gaps ("jittery", `Play2.vbs`). `play.c` clears
  its solenoids every second frame and sets each again when the ROM strobes it, so a coil strobed
  earlier leaves the game-on off meanwhile.
  - ppuc takes it for off only after 200 ms (`src/GameOnHold.h`). On is on at once. The flippers stay
    live that much longer after a game or a tilt; the coin door cuts them on the boards at once.
  - The 200 ms are the driver's longest strobe pass (8 x 20 ms) and a margin, not measured with a ROM.
  - The other coils have the same gaps and no hold: a coil the ROM keeps on may arrive as several
    pulses. To be looked at with a ROM.
- **Spain 82 and Meg-Aaton** (`gl_mPLAYMATIC3*`) have no platform: no script names their game-on.
- **`ZAC1` and `ZAC2`** have no game-on solenoid. ppuc reports one of its own, 33, from what
  `core_updateSw` in `zac.c` goes by (`src/MadeGameOn.h`):
  - `ZAC1`: on while solenoid 26 is off. That counts only once 26 has been on for 500 ms, because it
    is off before the ROM has written it and the flippers would be live while the ROM boots.
  - `ZAC2`: on while lamp 20 is on.
  - The three prototype games (`zacproto.c`, game-on 17) and Tecnoplay's (`tecnoplay.vbs`) have other
    numbers and no platform.
- **`INDER1` and `INDER2`** are two drivers with a game-on each (`inderp.c` 9, `inder.c` 5).
  - `inder_centaur.vbs` and `inder_skateboard.vbs` have the flipper buttons at 151 and 153. The
    driver of these games numbers them 131 and 133 (`INDERP_m2sw`).
  - `inder.c` clears its solenoids every fourth frame and relies on the ROM writing them again within
    the next. How often it does is not known, so ppuc holds this game-on for 200 ms as well
    (`src/GameOnHold.h`). The other coils have no hold.
- **`PEYPER`:** `peyper.vbs`, `solarwars.vbs` and the driver disagree. PPUC follows the driver:
  - Game-on is 30, which `peyper.c` makes of a lamp and releases the flippers with. The scripts have 17.
  - The flipper buttons are 101 and 103 (`PEYPER_m2sw`). The scripts' 81 and 83 are other switches.
  - Sir Lancelot (`lancelot.c`) is other hardware and has no platform.
- **`MAC` and `CICPLAY`** share `mac.c`, which releases the flippers with solenoids 9 and 15 together on
  a MAC and with 9 on a CICPlay. The boards know one game-on solenoid, so ppuc makes 33 of the two
  (`src/MadeGameOn.h`). `mac.vbs` has 10, which the driver does not use for it.
- **`LTD3`** is System III. System 4 has no platform: `ltd.c` calls `core_updateSw(0)`, the ROM drives
  the flipper coils itself, and nothing says that a game runs. The boards would cut every coil.
- **Switches beside the matrix of `GTS80` and `SPINBALL`** are not the VPX script's. libpinmame offers
  each switch once, by the driver's `m2sw`, and that numbers them as column 0: a System 80's slam
  tilt is 69 (-1 in `sys80.vbs`), its sound test 39 (-4), a Spinball's contact test 20 (-8). ppuc
  has no other way to reach them.
- **`GTS3`:** Start is 3 on alphanumeric games and 4 with a DMD. Later ones have a coin door switch, 6.
- **`WHITESTAR`:** Apollo 13 and GoldenEye have Tilt 1, Start 3, Slam Tilt 8 and the flipper buttons
  63 and 64 (`sega2.vbs`).
- **`CAPCOM`:** Breakshot has no switch board. Its slam tilt, tilt and buy-in are 29 to 31.
- **GI on `WHITESTAR` and `SAM`** is one relay, GI string 1, on or off as the ROM switches it. It is on until
  the ROM has turned it on once (`src/GiString.h`).
- **GI elsewhere beside WPC** is always on. PinMAME reports a GI string for `GTS80`, its tilt relay,
  which is not used. On `SYS11`, `DE` and `GTS3` the GI relays are solenoids: `coilGiMappings`
  follows them, on `SYS11` mostly inverted (the relay turns the GI off).

### Switches 0 and below

PinMAME numbers what a machine has beside its matrix 0 and below. The bus and PPUC's rules know 0
to 255, so these fold into the top of that range:

| PPUC | 240 | 241 | 242 | 243 | ... | 247 | ... | 255 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| PinMAME | 0 | -1 | -2 | -3 | ... | -7 | ... | -15 |

- `io-boards.yaml` may have either. libppuc folds the numbers when it reads the file
  (`src/SwitchNumbers.h`); ppuc unfolds them for the ROM.
- Where a switch is *named* rather than declared (`coinDoorClosedSwitch`, `fastFlipSwitch`, a
  trigger), 0 still means none: write 240.
- 200 to 239 are a machine's own switches. The ROM never sees them.
- Before this change 200 to 241 were kept from the ROM, so -1 (a SAM's Plus) could not be
  reached. 242 to 255 have always worked.

### What a SAM needs

- **Game-on (33)** is not in the hardware. PinMAME reads it from the ROM's memory, at an address
  it knows for some ROM versions only: for Star Trek `st_161h`, `st_162` and `st_162h`. With
  another version a game never seems to start and the high power stays off.
- **The ROM's own coil test** runs outside a game, with 33 off: the boards do not fire. Use PPUC's
  coil test, or `ignoreGameOn` on an output that must.
- **The coin door** has no switch the ROM reads. One wired to a board gets a number of its own
  (200 to 239) and is named in `coinDoorClosedSwitch`.
- **End-of-stroke switches** are not read by the emulated ROM. The boards use them.

## 2. Lamp levels and colors

### What the systems do

- **Matrix lamps (all vendors)** are bulbs or single LEDs that are strobed. On and off is all
  their ROMs mean, and PPUC's heat-up and afterglow stand in for the bulb.
- **LED boards beside the matrix (SAM)** get a brightness per LED from the ROM. PinMAME has them
  as lamps from 81 up. A Star Trek LE has four boards: 81-144, 146-209, 211-274 and 276-339.
- **RGB inserts** are three such channels, each a lamp number of its own (Tron's ramps: 101-103
  and 104-106). The ROM mixes the color by the three levels.
- **SPIKE 1** has LED channels only, all with levels.
- **Flashers (SAM)** are bulbs on solenoid outputs. On a Star Trek LE: 17-21, 23 and 25-32.
  PinMAME can report their brightness.

### What PPUC does not pass on

- `PluginEngine::SampleOutputs()` turns a level into 0 or 1, so a fade is a step. Only the lamps of
  an insert with mixed colors (B) keep theirs.
- `kAdminLampColor` sets one lamp's color per bus pass. That suits a rule that changes a color now
  and then, not a ROM that fades dozens.

### Built: an LED that mixes three lamps (A)

An LED may follow three lamps, one per channel. In `io-boards.yaml`:

```yaml
lamps:
  - { description: 'Warp insert', ledNumber: 12, red: 101, green: 102, blue: 103 }
```

- **Eight colors.** The board lights each channel from its own lamp's on or off, which the output
  frame carries already. There is no new frame and the bus is not busier.
- **All three** keys are needed, with a lamp of its own each. `number` and `color` do not go
  beside them, and nothing else may light the LED.
- **Heat-up and afterglow** of the string work per channel: a color fades into the next one.
- **`ppuc.setLampColor()`** does not reach such an LED, because the ROM's lamps are its color. It
  returns `false`.
- **Lamp tests** show the three lamps one after the other: "(red)", "(green)" and "(blue)".
- **Firmware 0.5.16** or later on the board. An older one ignores the setting and the LED stays
  dark; the log says so once per board. Machines without such LEDs need no update.

### Built: lamp numbers above 255 (C)

The project, the logs and the rules use PinMAME's number, whatever it is. A board keeps lamp
numbers in a byte, so libppuc gives the lamps above 255 free numbers on the bus
(`src/LampNumbers.h`).

- **Numbers up to 255** are the same on the bus as ever, so existing machines see no change.
- **At most 256 lamps** in one game. libppuc refuses a config with more.
- **Any firmware** does it: the boards see ordinary numbers.
- **On the bus only:** what reads the wire or the board simulator's `lamp` events sees the free
  number. With `debug: true` libppuc lists which lamp has which.
- **A B2S backglass** of a game without a ROM still gets lamps 1 to 255 only.

### Built: mixed colors for RGB inserts (B)

What matters is an insert that lights in different colors. General brightness is PPUC's own setting
and needs nothing from the ROM. So there is no level frame, only the color of marked inserts, over
the command that is there already (`kAdminLampColor`).

**What the ROMs send** (read in PinMAME, `sam.c` and `spike1_devices.cpp`):

| System | Per LED channel |
| --- | --- |
| SAM, AC/DC LE and Metallica | 0-100, 48 channels for 16 RGB LEDs; GI strings 0-50 |
| SAM, Star Trek, Mustang, The Walking Dead | 0-255; The Walking Dead adds a fade mode, which PinMAME ignores |
| SPIKE 1 | 0-255 and a fade time; PinMAME computes the levels in between |

- **No color command** in any of them: a color is always three separate channel levels. An insert
  that switches from red to orange is a change of the green channel.
- **GI strings and flashers** of SPIKE 1 are LED channels as well. They stay out of this.

**The setting,** beside the three lamps:

```yaml
lamps:
  - { description: 'Warp insert', ledNumber: 12, red: 101, green: 102, blue: 103, mixColors: true }
```

**How it works:**

- **One lamp on the bus.** To its board such an LED is an ordinary lamp: on when any channel is on.
  libppuc gives it a free number, so 60 inserts need 60 lamps of the 256, not 180. The three lamps
  are on the bus only if one of them starts an effect.
- **The color** comes from the three levels: scaled so that the brightest channel is full, then each
  channel in one of 4 steps. That gives orange, pink, turquoise and white besides the pure colors. A
  step is only left when the level is clearly in the next one, so nothing flickers at an edge.
- **A fade up or down costs no color frame**, as the scaled color stays the same. The board's heat-up
  and afterglow soften it. Up to level 8 of 255 the insert is dark.
- **On and off never wait for a color.** They are in the output frame as for every lamp. The color of
  a dark insert is held back, and those that wait longest go first.
- **The path:** `PluginEngine` passes the levels of these lamps only (`PPUC::GetMixedLamps()`),
  `InterceptorOutputs` lets a rule take a lamp over as before, `ppuc::LampMixer` in libppuc makes
  the color. The Lua rules still see on and off, and get no event when only a level changes.
- **Without the setting** nothing changes: eight colors by on and off (A), without any color frame.
- **Firmware:** 0.5.11 on every board of the machine. With an older one among them the inserts stay
  white and the log says so.

**What it costs,** measured on the board simulator with Star Trek LE's recorded lamps: 3 boards,
60 inserts, 12 s each. Median in ms, 95 % in brackets:

| | Without lamps | A, in play | B, in play | A, attract | B, attract |
| --- | --- | --- | --- | --- | --- |
| A switch reaches the host | 5.0 (8.3) | 5.2 (8.2) | 5.2 (7.7) | 5.0 (8.3) | 4.9 (7.7) |
| An insert goes off | - | 18 (30) | 18 (30) | 19 (30) | 18 (29) |
| An insert goes on | - | 18 (31) | 18 (29) | 18 (30) | 16 (29) |

- **Neither switches nor lamps get slower.** The differences are within what one run varies.
- **The ROM itself** (`st_161h`, attract mode, 50 s through ppuc and the simulator) shows 26 colors on
  the LEDs; with A there are 7 at most.
- **Not yet seen on a machine.**

**How late a color is,** computed from recordings of the ROM (50 s of attract mode and three games
of 56 s with random hits, one color per pass of 7.5 ms):

| 4 steps, one color per pass | In play | Attract mode |
| --- | --- | --- |
| Color changes the ROM makes | 11 to 12 a second | about 290 a second |
| Color frames sent | 9 a second, 0.5 % of the bus | 116 a second, 7 % |
| A color is late by (median, 95 %, longest) | 8 to 15, 90, 165 ms | 203, 405, 443 ms |
| Lit time in a color not up to date | about 2 % | 60 % |

- **In play the command is enough.** Colors shown, by lit time: red 48 %, green 14 %, orange 13 %,
  white 10 %, blue 6 %, turquoise 3 %, light blue 3 %, yellow 2 %. So 17 % are mixed colors that A
  cannot show, on 15 of the 60 inserts often.
- **In the attract mode it is not:** all inserts run through the rainbow at once. Their on and off
  stays right, the colors trail by up to half a second. Nothing is played then.
- **If that disturbs:** a frame with up to 8 lamps and their colors in 2 bytes each would need 9
  bytes plus 2 per lamp. It would be late by 30 ms at most and use less of the bus (4.5 %). It needs
  new firmware on every board, so only after the simple way was seen on a machine.
- **Not covered:** most modes and multiballs, and other machines.

**Dropped:** a frame for levels of all marked lamps (`kAdminLampLevels`), with it the rule of one
board per chain, and modulated flashers. Should a machine need true fades, that design is in this
file's history (commit 6d1932c).

### Coils: the decision stands

PPUC does not take a coil's strength from the ROM: `power`, `holdPower` and the pulse times are
set per coil. Checked against PinMAME's SAM driver:

- PinMAME reports ordinary SAM coils as on or off (`CORE_MODOUT_SOL_2_STATE`). The ROM's PWM does
  not come through, so there is no strength to follow.
- A coil that the ROM holds by PWM stays "on" for PPUC, and `holdPowerActivationTime` and
  `holdPower` do what the ROM's PWM did.
- PWM on a flipper only makes it release later: PinMAME waits 14 ms to be sure. PPUC's flippers
  are fired by the boards from the buttons and do not see this.
- Flashers are the exception. They are lamps on solenoid outputs, and on or off is enough for them.

### Order of work

1. A and C, with the config tool's fields and tests. **Done**, tested on the board simulator, not
   yet on a machine.
2. B. **Done** as well, measured on the board simulator.
3. All of it on a machine.

### To decide

- Whether SPIKE 1 needs more than 256 lamps in one machine. If so, C is not enough.
