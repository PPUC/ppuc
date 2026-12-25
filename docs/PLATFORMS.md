# Platforms: PinMAME's Numbers, Lamp Levels and Colors

What the vendors' systems have in common for PPUC, and where they differ. Part 1 describes what is
built. Part 2 is about lamps: **LEDs that mix three lamps and lamp numbers above 255 are built,
mixed colors for RGB inserts are a design** that needs no change to the wire protocol.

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
| `GTS1` | Gottlieb System 1 | 17 | row x 10 + column - 1 | none: Test 0 |
| `GTS80` | Gottlieb System 80 | 10 | row x 10 + column - 1 | none: Test 7 |
| `GTS3` | Gottlieb System 3 | 32 | strobe x 10 + return, from 0 | none: Diagnostic -8 |
| `CAPCOM` | Capcom | 51 | column x 8 + row + 8 | none: Diagnostic 8 |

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

### What PPUC loses today

- `PluginEngine::SampleOutputs()` turns every level into 0 or 1, so a fade is a step, and a color
  mixed of levels is one of eight.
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

### Proposal: a few more colors for RGB inserts (B)

What matters is an insert that lights in different colors. General brightness is PPUC's own setting
and needs nothing from the ROM. So no level frame, only the color of marked inserts, over the
command that is there already (`kAdminLampColor`).

**What the ROMs send** (read in PinMAME, `sam.c` and `spike1_devices.cpp`):

| System | Per LED channel |
| --- | --- |
| SAM, AC/DC LE and Metallica | 0-100, 48 channels for 16 RGB LEDs; GI strings 0-50 |
| SAM, Star Trek, Mustang, The Walking Dead | 0-255; The Walking Dead adds a fade mode, which PinMAME ignores |
| SPIKE 1 | 0-255 and a fade time; PinMAME computes the levels in between |

- **No color command** in any of them: a color is always three separate channel levels. An insert
  that switches from red to orange is a change of the green channel.
- **GI strings and flashers** of SPIKE 1 are LED channels as well. They stay out of this.

**How it works:**

- An LED with `red`, `green` and `blue` gets one more setting for mixed colors. To its board it is an
  ordinary lamp with one number: on when any channel is on.
- libppuc makes the color of the three levels: scaled so that the brightest channel is full, then
  each channel rounded to one of 4 steps. That gives orange, pink, turquoise and white besides the
  pure colors. A change near the edge of a step must not flicker between two colors.
- **A fade up or down costs no color frame**, as the scaled color stays the same. The board's heat-up
  and afterglow soften it.
- The color goes out before the lamp lights, so it does not flash up in the old one.
- **Without the setting** nothing changes: eight colors by on and off (A), without any color frame.

**What it costs on the bus:** 15 bytes, 0.6 ms at 250000 baud, for an insert that changes its color.
At most one per pass, as today; switches and coils go first (decided 2026-12-25). Calculated, not
measured: measure a switch's delay on the board simulator with and without color changes.

**Firmware:** none to write. Every board needs 0.5.11, which `ppuc.setLampColor()` needs already.
Any number of boards may have such inserts.

**Measured on Star Trek LE** (`st_161h` in PinMAME, 50 s of attract mode and three games of 56 s
with random hits; the bus is computed with passes of 7.5 ms). The machine has 60 RGB inserts:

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
2. B: the colors of Star Trek LE are recorded. Build it, measured on the board simulator.

### To decide

- Whether A alone is enough to start with. That depends on the machine: a Star Trek LE has the
  four LED boards above; what the other models use has to be checked on the machine or its manual.
- Whether SPIKE 1 needs more than 256 lamps in one machine. If so, C is not enough.
