# The LED channels of the PPUC/CPU - plan

Status: phase 1 is built and waits for its test on hardware. Phase 2 is built
and tested against the board simulator. Phase 3 is built and tested with a real
game on simulated boards, the SPI replaced by a log; the test on a Pi is open.
Phase 4 is built. Phase 5 is prepared; no image has been built with it yet
(2026-12-23).

## Goal

The PPUC/CPU carries, besides the Raspberry Pi, an RP2350 that drives the LED
panels of the DMD. It also has four addressable LED channels, made for speaker
lights. A machine that shows its DMD on a monitor has no panels, but the
channels are still there. They should then play the effects of a game's LED
strings, driven by ppuc-pinmame over SPI.

**In:** WS2812FX effects, static color included, on a strip or on its segments,
with the triggers, priorities and repeats that IO boards have.

**Out:** lamps, flashers and GI assigned to individual LEDs, and pixel data. A
lamp can still trigger a static color on a segment of one LED.

**Condition:** no separate firmware for machines without panels. One regular
update serves both, and the board needs no setup on site.

## What was missing

Until now the number of LEDs is set in the DMD's own menu, which needs a panel,
and an effect always covers the whole strip. **So the Pi sends both**, the LED
count and the segments. They live in the game's configuration, as for every IO
board.

Ambient lighting from the colorization editor stays as it is: one static color
for the left strip and one for the right.

## Design

```
ROM / Lua -> libppuc -+-> RS485 -> IO boards
                      |
                      +-> effect scheduler -> ppuc -> VPX plugin bus
                                                          |
Serum plugin (speaker lights) ----------------------------+
                                                          v
                    DMDUtil plugin -> libdmdutil -> libzedmd -> SPI -> RP2350
```

The DMDUtil plugin already owns the SPI of a machine with panels. It owns it
without panels too, so there is one way to the RP2350 and never two parts of
ppuc opening the same device.

### SPI and libzedmd (phase 1)

Every transfer is a picture and 192 bytes after it. Two new packets can take the
place of those 192 bytes, described in libzedmd's `ZeDMDLedPacket.h`:

| Packet | Contents |
|---|---|
| Setup, one per channel | LED count, LED type and color order, brightness, up to 10 segments (first and last LED) |
| Segment effects, up to 8 per packet | Channel, segment, mode, speed, options, three colors, start number |

- **Number of LEDs:** no limit of its own, as on an IO board. The memory of the
  RP2350 sets it. The power supply is the user's: a long strip needs its own.
- **Ten segments per strip** is the limit of the WS2812FX library.
- **Older firmware ignores the packets.** A new ppuc does no harm there, and an
  old ppuc or ppuc-dmd keeps working with new firmware.
- **Lost packets repair themselves.** SPI has no way back, so libzedmd repeats
  setup and effects about once a second. The start number tells a new effect
  from a repeated one, so a repeat restarts nothing.
- **The picture is not touched.** A packet goes out with the last picture once
  more, or with a black one if there was none.
- **If ppuc goes away,** the strips it defined go off after five seconds.

The calls are `ZeDMD::SetLedStrip()`, `SetLedEffect()` and `ReleaseLedStrip()`.
`zedmd-led-test` plays effects on up to four strips, with or without panels:

```shell
zedmd-led-test --segments 4 60 60 144 30
```

### The configuration

The strings belong to the PPUC/CPU, which the configuration already knows as the
bus master (`rs485.master = cpu`). It is no IO board: it has no number, takes
none of the eight bus addresses, and there is nothing to add to `boards`.

So its strings get a list of their own, with the fields a string on an IO board
has, except `board`:

```yaml
cpuLedStripes:
  - port: 21        # 21-24, the four channels
    ledType: GRB
    brightness: 50
    amount: 144
    # segments and effects as on any board
```

Nothing that works with board numbers needs a special case, and an older ppuc
does not know the list and plays without it.

### libppuc

- Reads `cpuLedStripes`. `lamps`, `flashers` and `gi` there are a configuration
  error with a clear message.
- An effect scheduler does what `EffectsController` does on an IO board:
  triggers from switches, lamps and named effects, priority per segment,
  duration, repeat, and resuming a suspended effect. Its output is "segment X
  now shows effect Y" through a callback. libppuc knows nothing about SPI.
- A lamp used only as a trigger here must not be reported as unmapped.
- The host calls `GetCpuLedStrips()` and `SetCpuLedEffectCallback()`. The values
  are those `SetLedStrip()` and `SetLedEffect()` of libzedmd take.

One difference to an IO board, found by the comparison: a switch wired to
another board does not start an LED effect there before io-boards 0.5.14, though
it is meant to. On the PPUC/CPU it does.

### ppuc

- Sends two messages on the plugin bus, defined in `plugins/LedStripPlugin.h` of
  our VPX fork: `SetStrip` once per string, `SetEffect` whenever a segment starts
  to show something else.
- The bus belongs to the main loop. The callback comes from libppuc's own thread
  and only leaves the latest effect of each segment for the main loop to send.
- When the game has `cpuLedStripes` and `[ZeDMD-SPI] Enabled = 0`, ppuc sets the
  plugin's `ZeDMDSPILedsOnly`. Speed, width and height still come from
  `[ZeDMD-SPI]`: the size must match the firmware's panel size, attached or not.

### DMDUtil plugin and libdmdutil

- The plugin takes both messages and hands them to libdmdutil:
  `DMD::SetLedStrip()`, `SetLedEffect()` and `ReleaseLedStrip()`.
- libdmdutil keeps what they set, because it looks for its displays in a thread
  of its own. Strips that come before the SPI is open are not lost.
- With `ZeDMDSPILedsOnly`, libdmdutil opens the SPI for the LEDs alone. It is no
  display then: it gets no pictures, and nobody takes it for a DMD.
- libzedmd sends from its own thread. A call only leaves a note for it, so SPI
  never delays the main loop, and the RS485 bus has threads of its own anyway.
- No SPI device: one line in the log, and the game runs without these LEDs.
- A colorization's speaker lights reach the plugin from the Serum plugin, on the
  same bus. They use the channels the game does not configure; the firmware
  ignores them on the others.

### The image (dmd-zedmdos)

- The firmware files are on the boot partition, in `ppucdmd-firmwares`, one
  folder per panel size. A machine without panels takes `128x32_sl`, which fits
  the default size in `[ZeDMD-SPI]`.
- A file copied to `pico_update` is flashed at the next start. This works with
  neither ZeDMD nor ZeDMD-SPI enabled in `ppuc-dmd.ini`, too: the updater then
  takes only a `.hex`, and only if an RP2350 answers.
- Nothing is flashed by itself: the image cannot know the panels.

### config-tool-qt

- With the PPUC/CPU as bus master, it offers its four LED ports: LED strings
  with segments and effects, without lamps, flashers and GI. With a USB-RS485
  adapter there are none.
- The strings can be placed on the playfield page like any other, by their
  segments.
- The check reports strings left over after a change to the USB adapter, two
  strings on one port, more than ten segments, and single LEDs on them.
- `wiring.md` and the wiring diagram show the four ports.

## Phases

| # | Content | Repositories | Done when |
|---|---|---|---|
| 1 | The two packets, firmware, libzedmd calls, small test program | DMD firmware, libzedmd | Four strips of different length run different effects on several segments, without a panel too. ppuc-dmd with a panel behaves as before |
| 2 | `cpuLedStripes`, scheduler, callback | libppuc | The same triggers start the same effects as on a simulated IO board |
| 3 | Bus messages, SPI for LEDs alone, colorization lights | ppuc, VPX fork (DMDUtil plugin), libdmdutil, dmd-zedmdos (patches) | A real game runs on a Pi with monitor and IO boards |
| 4 | The PPUC/CPU's LED ports in the editor | config-tool-qt | A string can be set up and checked |
| 5 | Firmware in the image, handbook | dmd-zedmdos, ppuc | Works on a fresh image |

**With LED panels attached** the same way works in principle: the plugin passes
the strips to the display it already has. It is not part of any phase's test yet.

## Risks

- **Two effect schedulers**, on the IO boards and in libppuc, can drift apart.
  Phase 2 therefore tests both with the same cases, using the board simulator.
- **Old firmware cannot be detected.** The handbook names what is needed: the
  firmware with speaker lights (`_sl` in its file name), 6.1.5 or newer.
- **RS485 timing: low.** Flash already runs an HD ZeDMD over SPI together with
  RS485 on the Pi's GPIO. A look at `bus health` in phase 3 is enough.
- **Power.** How much current the board's LED connectors carry is not checked.
