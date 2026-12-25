# Platforms: PinMAME's Numbers, Lamp Levels and Colors

What the vendors' systems have in common for PPUC, and where they differ. Part 1 describes what is
built. Part 2 is about lamps: **LEDs that mix three lamps and lamp numbers above 255 are built,
brightness levels are a design** and would change the wire protocol.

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

### Proposal: levels

**B. A level frame.** A new admin command, `kAdminLampLevels`, carries levels that changed:

| Bytes | Content |
| --- | --- |
| 0 | index of the first level in the board's list |
| 1 ... | levels 0-255, one byte each, at most 24 |

- **One board per chain** has levels (decided 2026-12-25). libppuc and the config tool refuse a
  second one. The frame names that board, as admin frames do, and the others ignore it.
- **No lamp numbers on the bus.** The board's lamps with levels, and its flashers, form one list in
  the order of the configuration. The three channels of an RGB insert stand side by side in it.
- **Firmware:** still every board needs a version that knows the command, once. All boards hear
  every frame, and one that does not know a command resyncs its parser.
- **Not limited to it:** RGB inserts by on and off (A) and colors set by rules work on any board, as
  they do not add this load.

- **Which lamps:** those the board declares with `levels: true`. All others stay as they are, and a
  machine without such lamps never sees the frame.
- **On and off** stay in the output frame. A lost level frame leaves a lamp at an old brightness,
  never stuck on or off; the host repeats levels that have settled.
- **Smoothness:** the board fades from the old level to the new one over the host's interval,
  so 25 levels a second look continuous.
- **Heat-up and afterglow** are off for these lamps: the ROM's levels are the curve.

**D. ppuc passes levels through** (`SetLampLevel()`) and asks PinMAME for modulated flashers.
The matrix lamps stay on/off.

### What it costs on the bus

At 250000 baud a byte takes 40 µs. A level frame is 10 bytes plus one per level.

| Levels in a frame | Frame | Time |
| --- | --- | --- |
| 1 | 11 bytes | 0.4 ms |
| 8 | 18 bytes | 0.7 ms |
| 24 | 34 bytes | 1.4 ms |

- **Reactivity comes first** (decided 2026-12-25): switches and coils always go before levels. Levels
  only use bus time that is free, and the smallest limit per pass that still looks smooth is taken.
  The delay of a switch is measured on the board simulator, with and without levels, before any of
  this gets into the firmware.
- **Few lamps need levels:** most SAM and SPIKE 1 games change colors on a small number of lamps
  only. Levels go out for the marked lamps alone, and only when they change. 8 entries per pass
  (18 bytes, 0.7 ms) are the starting point, not 24. How many lamps a machine has is still to be
  checked per machine.
- One frame per pass at most, behind the output frame's trigger events, so a switch waits no more
  than 1.4 ms longer. A config value lowers the 24 where latency matters more.
- A pass is about 7.5 ms on five boards. With 8 levels each that is about 120 frames, or 970 levels
  a second: 39 channels (13 RGB inserts) fading at once at 25 levels a second. With 24 it is about
  108 channels. More fading at once gets coarser, not slower: each lamp's newest level wins.
- These are calculated, not measured. Measure on the board simulator before the firmware is
  released.

### Coils: the decision stands

PPUC does not take a coil's strength from the ROM: `power`, `holdPower` and the pulse times are
set per coil. Checked against PinMAME's SAM driver:

- PinMAME reports ordinary SAM coils as on or off (`CORE_MODOUT_SOL_2_STATE`). The ROM's PWM does
  not come through, so there is no strength to follow.
- A coil that the ROM holds by PWM stays "on" for PPUC, and `holdPowerActivationTime` and
  `holdPower` do what the ROM's PWM did.
- PWM on a flipper only makes it release later: PinMAME waits 14 ms to be sure. PPUC's flippers
  are fired by the boards from the buttons and do not see this.
- Flashers are the exception. They are lamps on solenoid outputs and follow part 2 (B).

### Order of work

1. A and C, with the config tool's fields and tests. **Done**, tested on the board simulator, not
   yet on a machine.
2. B and D, first on the board simulator, then measured on a machine.
3. Firmware that does not know the command resyncs its parser on it, as with `kAdminLampColor`:
   the host sends it only when every board reports a version that has it.

### To decide

- Whether A alone is enough to start with. That depends on the machine: a Star Trek LE has the
  four LED boards above; what the other models use has to be checked on the machine or its manual.
- Whether SPIKE 1 needs more than 256 lamps in one machine. If so, C is not enough.
