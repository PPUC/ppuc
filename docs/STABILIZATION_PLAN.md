# Stabilization Plan — Measurement-Independent Work

**Status: in progress.** Sections carrying **done** have landed; the rest is
still proposal.

Most of this plan proceeds **without** the RS485 bus measurement described in
[`BUS_MEASUREMENT.md`](BUS_MEASUREMENT.md), and nothing here changes frame
layout or the runtime protocol.

Phase 2.4 is the exception, and deliberately so. The measurement needs hardware
built to attach a logic analyser and has not been possible to complete, while
two transport defects turned out to be identifiable from the code alone and
independent of whatever it will show. Those have been fixed. What remains in
that phase is what genuinely needs the measurement, or at least one session of
the bus health counters, and is marked as such.

Rationale and priorities come from [`ASSESSMENT.md`](ASSESSMENT.md).

---

## Guiding constraints

1. **Transport timing changes only where the defect is identifiable without
   the measurement**, and only one at a time so a regression has one candidate
   cause. Anything resting on a guess about the bus still waits.
2. **No protocol changes on the wire.** Sequence validation, heartbeat and error
   frames all wait — they need the bandwidth picture first.
3. **Tests must not require hardware.** Everything below runs on a laptop and in
   CI. Hardware-in-the-loop is a later, separate step.
4. **Safety properties get tests before they get refactors.**

---

## Phase 1 — Test harness (do this first)

Nothing else is safe to change until there is something to catch regressions.
This phase adds no behaviour; it only creates the ability to assert.

### 1.1 Test frameworks — **approved**

- **doctest** for `libppuc` and `ppuc`. Single header, no build-system
  integration required, matching the existing pattern of staging dependencies
  into `third-party/include`.
- **Unity** for `io-boards`, run natively with `pio test -e native`. It is what
  PlatformIO ships, so no fighting the toolchain.

### 1.2 `libppuc` test target

- Add a `PPUC_BUILD_TESTS` CMake option, default `OFF`, `ON` in CI.
- `tests/` directory, one binary, `ctest` integration.
- No new external dependencies beyond the vendored header.

### 1.3 `io-boards` native test environment

This is the one place with real friction, and it should be understood before
approval.

`PwmDevices` — the code most worth testing — includes `<Arduino.h>` and depends
on `EventDispatcher`, which in turn pulls in the whole protocol and serial
stack. Testing it natively needs two test doubles:

- an **Arduino shim** providing `millis()`, `analogWrite()`, `digitalWrite()`,
  `pinMode()`, `byte` — with `millis()` driven by the test so time can be
  advanced deterministically
- an **EventDispatcher stub** implementing only what `PwmDevices` and
  `HighPowerOffAware` actually use: `addListener()` and `getSwitchState()`

This is a bounded piece of scaffolding in a `test/` support directory, **not** a
refactor of production code. No production file needs to change in this phase.
If it turns out a seam is genuinely required in production code, that becomes a
separate proposal rather than something smuggled in here.

- Add `[env:native]` to `platformio.ini`.
- `pio test -e native` runs on a laptop and in CI.

### 1.4 Wire tests into CI

Add a test job to `libppuc` and `io-boards` workflows. Keep them fast; a slow
suite gets ignored.

**Phase 1 deliverable:** `pio test -e native` and `ctest` both run green with a
handful of trivial assertions. No behaviour changed.

---

## Phase 2 — Safety invariants

The first real tests target the one thing that can damage a machine.

### 2.1 Pulse-envelope tests (`io-boards`)

The invariant to pin down, stated generally so it covers magnets and motors when
they arrive:

> **No configured solenoid may be energised beyond its declared protection,
> regardless of host behaviour.**

Cases:

- host on → off within `minPulseTime` → output stays on until the minimum
  elapses, then turns off
- host on and never off → output forced off at `maxPulseTime`
- fast switch closes → coil fires locally; switch opens during `minPulseTime` →
  coil stays on until the minimum elapses
- fast switch held closed past `maxPulseTime` → coil forced off, **and does not
  refire** until the switch has opened and closed again
- `holdPowerActivationTime` elapses → power drops to `holdPower`
- host disappears mid-pulse (no further events) → output still turns off

### 2.2 Coil configuration validator (`libppuc` + `config-tool`) — **libppuc done**

**Decisions taken** (2026-08-03): field names are `dualWinding: true` with an
optional `eosSwitch: <number>`; severity is **warn**, to become an error once
game configs have been re-exported.

**Superseded for `eosSwitch`** (2026-11-16): `stopSwitches` (2026-08-10) is the
field the board acts on, and `eosSwitch` was never read by anything. config-tool
no longer has `field_eos_switch`, libppuc reports an `eosSwitch` as unused, and
a `dualWinding` coil with `stopSwitches` is refused.

Implemented in `libppuc`: the two fields are accepted, and a solenoid with
`maxPulseTime: 0`, no engaging hold power and no `dualWinding` is reported on
stdout with its path, description and YAML location. The `KNOWN GAP` test has
become a rejection test as it asked to.

Applies to every `pwmOutput` type **except lamps**, which are meant to sit on
indefinitely. That includes flashers: a flasher driven from a PWM output is an
incandescent bulb behind a driver transistor, and holding it on cooks the bulb
and its socket.

A flasher mapped to a WS2812 needs no such protection and is unaffected —
addressable LEDs are configured as a *role* inside a `ledStripes` entry and
never appear in `pwmOutput`. A test pins that boundary, so if the two sections
ever converge it shows up there.

Unknown types are treated as needing protection, matching `ResolvePwmType`'s
own fallback to solenoid: the safe default for an unrecognised load is to
assume it can burn.

Two things surfaced while testing:

- **`holdPower` alone is not protection.** `PwmDevices` only reduces power when
  `holdPowerActivationTime > 0`, so a hold power with activation time 0 never
  engages. A pre-existing test set exactly that and called it safe.
- The validator therefore requires `holdPower > 0` **and**
  `holdPowerActivationTime > 0` together.

**Still open:** the `config-tool` form and exporter, so the field can be set at
all. That means two new fields on the `pwm_device` node type
(`field_dual_winding` boolean, `field_eos_switch` entity reference, mirroring
`field_ball_search` and `field_fast_activation_switch`), the form display, and
the `pwmOutput` block in `GamesController`. Covering the exporter properly
needs Kernel tests rather than the unit suite added in that repo.

---

#### Original description

Every solenoid needs **at least one** thermal protection mechanism:

1. `maxPulseTime > 0`
2. hold power — `holdPower` plus `holdPowerActivationTime`
3. a dual-winding coil with an EOS contact

A dual-wound flipper with EOS and `maxPulseTime: 0` is correct. A single-winding
kicker with the same setting is a fire risk. **The configuration cannot
currently express the difference**, so this ordering is forced:

> **Narrowed by the pwmOutput tests.** `minPulseTime`, `maxPulseTime`,
> `holdPower` and `holdPowerActivationTime` are *already required to be
> present* — the existing validator rejects a `pwmOutput` entry missing any of
> them. So this work is not about adding fields or presence checks; it is
> purely about constraining their **values**. Today `maxPulseTime: 0` together
> with `holdPower: 0` is accepted, which is exactly the unprotected case.
>
> `libppuc/tests/test_pwm_output.cpp` characterises that in a test named
> *"KNOWN GAP: a solenoid with no thermal protection is accepted"*. It **will
> fail when this validator lands** — that failure is the prompt to rewrite it
> as a rejection test, rather than the behaviour changing silently.

1. Add a YAML field declaring a coil as dual-wound with EOS.
   *Decision needed: field name. Proposal: `dualWinding: true` alongside the
   existing `fastSwitch`/`ballSearch` boolean style, optionally with
   `eosSwitch: <number>` when the contact is wired to an input.*
2. Extend `libppuc` validation to require one of the three mechanisms, failing
   with the section path and YAML line/column like existing validation.
3. Add the field to the `config-tool` PWM device form and exporter.
4. Unit-test the rule in `libppuc`; ideally a PHPUnit test on the exporter.

*Note:* this will likely reject some existing game YAML. That is the point, but
it needs a deliberate decision — hard error or warning first, and whether
`ppuc_games` configs get fixed in the same change. **Recommendation: warn
loudly for one release, then error.**

### 2.3 Fast-switch double-fire fix (`io-boards`)

`PwmDevices::handleEvent()` drives a coil from the host `EVENT_SOURCE_SOLENOID`
path with no check for whether that coil is fast-switch managed. On modern games
where the switch is also reported to the CPU for scoring, the ROM's echo fires
the coil a second time, one bus cycle after the board already fired it — and
that second pulse also bypasses the stuck-switch re-arm latch.

The fix must be **narrow**: suppress *the next* host activation after a local
fast-switch fire, not all host activations. The ROM legitimately fires these
coils on its own — its ball search, or deliberate effects such as World Poker
Tour moving a flipper finger to indicate where the ball will be served.

Design points to settle during implementation:

- one-shot per coil, **time-bounded** so a stale flag cannot swallow an unrelated
  activation minutes later
- bounded counter rather than a boolean, for rapid repeat hits
- firmware, not host: only the board knows whether it actually fired, versus
  having declined because the re-arm latch was set
- the discrimination is inherently heuristic — the time window is the only
  signal available — and should be documented as such

Tests: local fire then echo within the window → single pulse. Local fire then an
unrelated ROM activation after the window → coil fires normally. No local fire,
ROM activation → coil fires normally.

**Real-machine validation is required before this ships**, and Flash will not
exercise it — it needs a game where those coils are CPU-driven.

### 2.3b Cool-down per output (`io-boards` 0.5.12, `libppuc`, `config-tool-qt`) — **done**

`maxPulseTime` bounded how long one pulse lasts, nothing how soon the next one
came. The only re-fire protection was the fixed 100 ms lockout of a sling or jet
fired by its own switch. A coil the ROM or the rules fire again and again could
overheat: Road Show's eyes, whose ROM keeps a heat counter of its own, which a
custom game's Lua would have to copy.

`coolDownTime` on a solenoid or motor keeps it off that long after every
activation, however it ended, in the board's configuration
(`CONFIG_TOPIC_COOL_DOWN_TIME`). A ROM or rules request in that time waits for
its end; a fast-flip switch closing in it must reopen first. libppuc and the
config tool refuse it on a flipper winding. It replaced the fixed 100 ms re-fire
lockout of a sling or a jet, which is now the board's fallback when a kick has
no cool-down; the config tool proposes 100 ms with the switch and warns
without a value, as libppuc does. Covered by
`io-boards/test/test_cool_down` and libppuc's `test_pwm_output`.

Open: the values. Nothing sets one yet; Road Show's eyes and lids want one from
the ROM's own drive (wpc-re `games/rs_l6/specs/red_ted_devices.md`), checked on
the machine.

---

## Phase 2.4 — Untangle the switch-reply turnaround (`io-boards`)

Found while reading `EventDispatcher.cpp`. Both items are prerequisites for the
delay sweep in [`BUS_MEASUREMENT.md`](BUS_MEASUREMENT.md) to produce
interpretable results, and neither changes the wire protocol.

### One knob currently moves two independent things

```c
postTxSettleUs = switchReplyDelayUs / 4      // capped at 2000
delayMicroseconds(switchReplyDelayUs);       // (1) BEFORE asserting DE
digitalWrite(rs485Pin, HIGH);
...
digitalWrite(rs485Pin, LOW);                 // DE off
delayMicroseconds(postTxSettleUs);           // (2) AFTER releasing
```

These guard different things:

- **(1) pre-TX delay** waits for the *previous* transmitter's line release to
  settle before this board drives the bus. Functionally it is *"wait for the bus
  to settle after whoever passed me the token let go."*
- **(2) post-TX settle** stalls core 0 after this board has already gone
  high-Z. It protects nothing on the wire.

Because (2) is derived from (1), reducing `switchReplyDelayUs` from 2000 µs to
200 µs also cuts the settle from 500 µs to 50 µs. **A short pre-TX delay with a
generous post-TX settle cannot currently be tested.**

**Change:** split into two independent configuration values. Keep the existing
config topic for the pre-TX delay; add a second for the post-TX settle. This is
small, and it makes the delay sweep interpretable.

*Note the physical reading of (1):* it is compensating for line-settle time
after driver release, which is exactly what bias strength governs. That gives
the falsifiable prediction in the measurement brief — strengthen the bias and
the required pre-TX delay should drop.

### DE is dropped on an estimate, not a completion signal — **done**

```c
hwSerial->write(frame, frameBytes);              // returns after queueing
delayMicroseconds(FrameWireTimeUs(frameBytes));  // bytes*10*1e6/baud + 200 µs
digitalWrite(rs485Pin, LOW);
```

`FrameWireTimeUs()` is a computed estimate with a fixed 200 µs guard. If it is
ever short, DE drops while bits are still shifting out and the frame is
truncated — corrupt at *every* receiver, which matches the reported symptom.

The comment explains this exists because `HardwareSerial::flush()` hangs in this
path. Reasonable — but polling the PL011 status register directly is not
Arduino's `flush()` and should not share its failure mode:

```c
while (uart_get_hw(uart0)->fr & UART_UARTFR_BUSY_BITS) { /* bounded spin */ }
```

`BUSY` stays asserted until the transmit shift register empties, giving the
exact completion instant.

**Change:** replace the estimate with a bounded poll of `BUSY`, keeping a short
timeout so a hardware fault cannot wedge the loop. This removes a whole class of
uncertainty from the turnaround and allows the 200 µs guard to shrink.

**Why precision matters here:** the ADM3483 datasheet (Table 4) gives driver
disable times `t_PHZ`/`t_PLZ` of **80 ns max**. There is no grace period — if DE
drops early the driver releases almost immediately and the remaining bits are
lost. By contrast the enable times are up to 1300 ns, and
`RS485_MODE_SWITCH_DELAY` is currently 50 µs, roughly 38× the required enable
time and 600× the required disable time. That is 100 µs per reply of pure
margin: not the dominant cost, but free to reclaim once the analyzer confirms
real turnaround behaviour.

**Validation:** both changes need the logic analyzer to confirm on hardware —
DE must fall after the last stop bit, never before. Implement now, verify when
the analyzer is available.

### Frame reads blocked the board for 8 ms — **done**

`EventDispatcher::readBytes()` busy-waited a flat 8000 µs for a frame. At
115200 a byte takes 87 µs, so that is 92 byte times spent waiting for one — and
it is a busy wait in the main loop, so nothing else runs while it spins. Not
`PwmDevices::update()`, which enforces `maxPulseTime`, and not the switch event
dispatch. A single false sync byte cost the board 8 ms of blindness.

A sender transmits a frame continuously, so waiting longer than its wire time
cannot recover a frame already lost. The timeout is now wire time + 500 µs.

| | before | after |
|---|---|---|
| header read | 8000 µs | 1134 µs |
| payload read | 8000 µs | 2089 µs |
| worst case per frame | 16.0 ms | 3.2 ms |

**This is where the host's 40 ms switch reply window came from.** Per board:
reply on the wire (1.65 ms at 64 switches) + blind time + turnaround.

- with the 8 ms timeout: 9.85 ms per board → **39.4 ms** for four boards
- after this change: 2.98 ms per board → **11.9 ms** for four boards

39.4 ms against a 40 ms window. The two constants were tuned against each other
and the relationship was never recorded, which is why the window looked
arbitrary and reducing it looked reckless.

### Still open in this phase

- The pre-TX and post-TX delays remain coupled (`postTxSettleUs =
  switchReplyDelayUs / 4`), so they still cannot be swept independently.
- `SwitchReplyWindowUs()` is unchanged at 40 ms. It now carries ~3.4× headroom
  rather than being exactly matched. Reducing it wants one session of
  `PPUCBusHealth::switchReplyMisses` first — the figures above cover wire time
  and known timeouts but not the board's main-loop latency, which is not
  measured.
- `ReceiveSwitchStateChain()` blocks the output path for the length of the
  window, so a slow chain delays coil and lamp updates. Fast-flip coils are
  handled board-locally and are not affected.

---

## Phase 3 — Protocol conformance

### 3.1 Conformance suite against `PPUCProtocolV2.h`

The suite lives in **`io-boards`**, next to the header it tests, because that
header is the protocol source of truth. `libppuc`'s `external.sh` already copies
the protocol headers into `third-party/include/io-boards/`; extend it to copy
the conformance tests too, so **both repositories run the same suite**.

Coverage:

- header layout and `kHeaderBytes == 5`
- CRC-16/CCITT over header + payload, including known-answer vectors
- big-endian field encoding for `SetupFrame`, `MappingFrame`, `ConfigFrame`
- frame size calculations for every type, at several bit-count configurations
- `BitsToBytes()` boundaries
- GI nibble packing/unpacking across the 5 strings, values `0..8`
- round-trip encode → decode for every frame type
- rejection of truncated frames, bad sync, bad CRC

This is what makes the SHA pin chain safe: host/firmware protocol drift becomes
a build failure instead of a hardware debugging session.

### 3.2 `libppuc` unit tests

Pure logic, no serial port:

- YAML schema validation — accept valid configs, reject each malformed case with
  the right path and location
- mapping derivation: sparse/high logical numbers → dense indexes, sizes equal
  the count of unique configured numbers, clamping at `kMax*Bits`
- switch group construction, including the reserved built-in `buttons` group
- `coilGiMappings` parsing
- virtual-board selection from `SetSkippedBoardsCsv()`

---

## Phase 4 — Diagnostics and consistency

### 4.1 Fail loudly on unmapped device numbers

`QueueEvent()` silently ignores lamp and coil numbers absent from the derived
mapping, so a mistyped number in YAML produces a dead output with no diagnostic.
Log once per unknown number — enough to diagnose, not enough to flood.

### 4.2 Firmware version reporting

A board's firmware binary is versioned independently of the protocol headers the
host was built against, and nothing detects a mismatch. Have boards report
`FIRMWARE_VERSION_*` during startup config, and have the host log it and warn on
an unexpected value.

*This one touches the wire and should wait for the measurement, unless it can
ride inside an existing config-ack field. Flagged here so it is not forgotten;
**not** proposed for immediate implementation.*

### 4.2c Host-side diagnostics — **done**

The same problem as 4.2b, on the other side of the bus, and fixed the same way:
observe without perturbing.

Every anomaly the host could detect — CRC failures, missed switch reply chains,
missing and rejected config acks, serial writes that failed or truncated, epoch
mismatches, dropped output snapshots, session resyncs, board status flags — was
silent unless `--debug` or `--debug-errors` was passed. A fault only visible
with tracing on is a fault nobody sees, and enabling tracing changes the timing
being diagnosed.

Now:

- **`PPUCBusHealth`** carries lifetime counts: chains attempted, clean, missed,
  session resyncs, config-ack retries and timeouts, serial write failures, CRC
  errors. Always collected. The pre-existing `m_switchReplyMisses` could not
  serve — it resets on any success, so it only ever caught three *consecutive*
  misses and an intermittent fault was invisible.
- **A 32-entry ring in RAM** holds the most recent anomalies with their text.
  `ppuc-pinmame` runs on a read-only Raspberry Pi with no console, so there is
  nowhere to log and nobody reading stdout; printing stays behind the debug
  flags, and `PPUC::GetRecentAnomalies()` retrieves the ring over ssh.
- Both are dumped at shutdown alongside the health counters.

Rate limited per anomaly kind: a broken bus raises the same fault every cycle,
and neither a terminal nor a 32-entry ring is served by a hundred identical
lines a second. The repeat count rides along on the next entry, so the
frequency survives the summarising.

**This is what makes the remaining Phase 2.4 items decidable.** Whether the
40 ms window is load-bearing is now a question one session answers.

### 4.2b Non-intrusive runtime diagnostics (`io-boards`)

**Status (2026-11-16, firmware 0.5.7):** done the other way round. The runtime
USB debug mode is gone - it is a `PPUC_USB_DEBUG` bench build - and the board
counts its diagnostics in RAM and reports them over the bus for
`kAdminDiagnosticsQuery`, read by ppuc after a run. The ring buffer below is not
built; counters answered the questions this week raised.

**The project cannot currently observe runtime health without changing it.**
Enabling the debug DIP switch:

- **disables the watchdog** (`main.cpp` skips starting it, because it interferes
  with USB debugging) — so the high-power-output shutoff is absent exactly when
  someone is investigating a problem on a live machine
- **stalls core 1 once per second**, via `rp2040.idleOtherCore()` wrapped around
  the blocking USB writes of the `V2DBG` counter line
- **blocks at boot** waiting for a USB CDC connection

The result is that a timing-sensitive fault cannot be diagnosed with the only
built-in instrument, because the instrument perturbs timing — and does so while
removing a safety net. This is a real obstacle to the reset/restart robustness
work, which is the top unresolved transport problem.

#### Design: timestamped binary ring buffer

The costs today are not the transport. They are `rp2040.idleOtherCore()`,
`Serial.print()` blocking when the CDC buffer fills, and `vsnprintf` into a
1024-byte stack buffer. Removing those makes plain USB CDC entirely adequate.

1. **Binary records, not formatted strings.**
   `{ uint32_t timestamp_us; uint8_t event_id; uint8_t core; uint16_t arg0;
   uint32_t arg1; }` or similar — a fixed-size struct write of tens of cycles,
   versus thousands for `vsnprintf`. **Format on the host**, not on the board.
   This is the single largest saving.
2. **One ring buffer per core.** Single producer each means no locks, no
   cross-core synchronisation, and `idleOtherCore()` disappears entirely.
3. **Microsecond timestamps** from `timer_hw->timerawl`. Cheap, and without them
   the log is useless for timing work.
4. **Non-blocking drain** from the main loop: check `Serial.availableForWrite()`,
   write only what fits, return. Never wait. Overflow drops the oldest records
   and increments a dropped-count — a lost diagnostic is always preferable to a
   disturbed machine.
5. **Investigate decoupling the watchdog from USB debugging.** Establish *why* it
   interferes. A silent, non-blocking debug mode may not need the watchdog off at
   all, which removes the safety asymmetry.

#### The part that matters most: survive a reset

Place the ring buffer in a linker section **outside `.bss`** so startup does not
zero it, with a magic word and a sequence counter to detect validity. Then when a
board wedges and gets reset, the log of what it was doing *immediately before*
the wedge can be read back afterwards.

This costs nothing during the fault — no transmission at all — and it is the only
instrument that works on a board that has stopped talking. Given that
reset/restart recovery is the top unresolved transport problem, and that a wedged
board will not report anything over USB while wedged, this is likely the highest-
value diagnostic in the whole plan.

A later, optional extension: read the buffer over **SWD** using a spare Pico as a
debug probe. That works even on a board that is no longer servicing USB, and
costs the firmware nothing at all.

#### Ruled out

- **DMA to USB CDC.** Not possible in this sense: USB on the RP2040 goes through
  the USB controller's DPRAM and TinyUSB, and there is no DREQ for USB endpoints.
  DMA-to-UART is real; DMA-to-USB is not.
- **A dedicated debug UART.** UART0 is the RS485 bus. UART1 exists but there is
  no free GPIO on IO_16_8_1 — 0/1/2 are RS485, 3–24 and 26/27/29 are ports, 25 is
  the LED, 28 is the board-ID ADC. It would require sacrificing a port pin;
  acceptable on a bench board, not in production.
- **PIO-based output.** Same pin problem, plus contention: `Switches` and
  `SwitchMatrix` both claim `pio0` and WS2812FX needs PIO as well.

None of these are necessary once records are binary and the drain is
non-blocking.

The record-buffer and host-side decoder logic is pure and unit-testable
natively, so it fits the Phase 1 harness.

*Note:* `CrossLinkDebugger` — which prints per event with `idleOtherCore()` on
every call — is currently inert, because both listener registrations in
`main.cpp` are commented out and `active` is therefore never set. Anyone
re-enabling it should know it would be ruinous for runtime timing as written.
It also formats into a 1024-byte stack buffer, which is worth revisiting before
it is ever used again.

### 4.3 Schema consistency check

Firmware config topics, `libppuc` validation and the `config-tool` exporter
describe the same schema in three places with no shared artifact. Full
single-sourcing is a large change; a cheap first step is a test that round-trips
a `config-tool` export through `libppuc` validation and fails on drift.

*(This gap is not theoretical: `coilGiMappings` was missing from the stack
documentation's section list precisely because it is declared differently from
its neighbours.)*

### 4.4 Pin-chain checker in CI — **done**

`tools/check-pins.sh` runs in CI with `GITHUB_TOKEN` and `--strict`.

Three bugs surfaced when it was actually made to matter. It compared against a
branch called `main`, but `PPUC/vpinball` and `PPUC/libdmdutil` are on `master`
and `mkalkbrenner/pinmame` is on `ppuc`, so those three 404'd and were reported
as unverified — never checked, and nothing said so. The `libdmdutil` sub-pins
were a guessed list naming three variables that do not exist while missing
`LIBUSB_SHA`, and a missing variable was skipped silently; it now reads
whatever that config declares. And "not on the default branch" was counted as a
failure for the forks, where it is the normal arrangement — the forks carry
PPUC commits on top of an upstream branch they do not push to.

---

### 4.5 Build system robustness

Two gaps found while wiring up `build.sh --test`, both of which cost real
debugging time and neither of which produced any error.

#### A rebuild that changes nothing must compile nothing

Four separate defects were making every build redo work that could not have
changed:

- `SOURCE_DIR_CACHE_BUSTER` was a wall-clock timestamp, so any build using a
  `*_SOURCE_DIR` could never hit its dependency cache.
- flite's artifact check tested for `install/include/flite` — a *directory*
  that the staging step never creates, since flite stages its headers flat. The
  check was therefore always false and flite rebuilt on every run, even with a
  matching SHA.
- Header staging used `cp` and `cp -r`, which do not preserve mtimes. Every
  staged header looked newer than the objects that included it on every run,
  cascading into a full rebuild of the Lua sources, `ppuc.cpp` and all of the
  VPX plugins.
- `B2SLegacyPlugin` was compiled and packaged on every build although
  `MediaPluginHost` only ever loads `PUP`, `AltSound` and `B2S`.

All four are fixed. The point of this item is that **none of them produced an
error** — they were pure waste that looked like normal build output, and they
survived because nobody was watching the clock.

**Add a CI job that runs the platform `build.sh` twice and asserts the second
run compiles nothing.** Grep the second log for `Building CXX object` /
`Building C object` and fail if any appear. That converts this entire class of
defect from invisible to a red build, cheaply and permanently.

#### `external.sh` is not transactional

`ppuc_clean_runtime_lib_dir` deletes the staged runtime libraries early and
repopulates them at the end. Any failure in between — and the script runs under
`set -e` for many minutes — leaves the tree **worse than before it started**,
with headers and libraries half-removed.

This is not hypothetical: during this work an abort partway through
`external.sh` left `libyaml-cpp.dylib` and `libppuc.dylib` missing, so the
*next* run failed with a completely different and misleading error. Debugging a
long build is hard enough without the previous attempt having corrupted the
inputs.

**Stage into a temporary directory and swap at the end**, or take a marker-file
approach so an interrupted run is detected and re-staged rather than silently
half-applied. Either removes the failure mode.

### 4.6 Switch matrix: review and repair (`io-boards`)

**The switch matrix has never worked.** It was rewritten around PIO state
machines, and in that form it not only failed to read the matrix correctly, it
also *blocked other updates* — lamps visibly suffered. The
`switch_matrix_refactoring` work (`6cff627` "re-use PIOs and SMs") improved the
blocking, but did not make the matrix itself function.

This has gone unnoticed in day-to-day testing because the main test machine,
Flash, uses **dedicated switches rather than the matrix**. So the feature is
both broken and unexercised — the worst combination, since nothing will surface
a regression and nothing has surfaced the original fault either.

Scope, roughly 720 lines:

| File | Lines |
|------|-------|
| `src/IODevices/SwitchMatrix.cpp` / `.h` | 431 |
| `src/IODevices/SwitchMatrixPIO/*.pio` (6 programs) | 175 |
| `src/IODevices/SwitchMatrix8x16.pio` | 114 (experimental, for `IO_16x8_matrix` — see 4.8) |

Approach:

1. **Do 4.7 first.** Dynamic PIO/state-machine allocation removes the
   hardcoded `pio0` and `sm = 2` assignments that make the current code hard to
   reason about. Repairing the matrix on top of manual allocation would build
   on the wrong foundation.
2. **Then decide whether PIO is the right mechanism for the matrix at all.**
   The rewrite has never worked. A conventional interrupt- or timer-driven scan
   may be sufficient at pinball switch rates and far easier to reason about —
   though note that 4.8 brings a second matrix board (`Out_8x10`, lamp matrix),
   so whatever is chosen should suit both.
3. **Get it under test before changing it.** The PWM tests
   (`test/test_pwm/`) show the pattern: the native environment plus a
   test-driven clock and pin recorder. Matrix scanning is column strobe plus
   row read — testable natively if the PIO layer is separated from the scan
   logic.
4. **Only then repair it on hardware**, ideally on a machine that actually uses
   a matrix.

**Do not treat "it compiles and the board boots" as evidence.** It has done
both throughout, while never reading a matrix correctly.

### 4.7 Allocate PIO state machines dynamically (`io-boards`) — **done**

**This is a prerequisite for the upcoming boards, not cleanup.**

Implemented in `io-boards/src/IODevices/PioAllocation.h`. Both consumers now
claim at program-load time; nothing is hardcoded to `pio0` or to a state
machine index. Two things fell out of the work that were not in the original
description:

- **Both matrix state machines must stay on one PIO block.** A GPIO's function
  select can only point at one block, and the matrix drives the column pins
  from one state machine while the other waits on those same pins. The
  allocator therefore places a device's slots together or not at all.
- **Reconfiguration leaked instruction space.** When polarity or row count
  changed, the old code added the new programs without removing the old ones.
  Release now happens before the re-claim.

Verified on the host with a PIO model in `test/stubs/hardware/pio.h`
(10 cases): co-location, all-or-nothing rollback, release, and no leak across
repeated reconfiguration. Both properties were mutation-tested. **Not yet
validated on hardware** — the firmware compiles and the allocation logic is
covered, but no board has run it.

PIO resources are currently assigned by hand. `SwitchMatrix` takes state
machines 0 and 1, and `Switches.h` hardcodes `int sm = 2` with the comment
*"State machine 0 and 1 are used by SwitchMatrix"*. `pio0` is hardcoded in both
`Switches.h` and `SwitchMatrix.h`. WS2812FX needs PIO as well. So the matrix
reserves two of eight state machines on every board whether or not that machine
has a matrix, and adding any new PIO consumer means hand-auditing the whole
allocation.

That does not survive the roadmap in 4.8: two of the three new boards are
matrix boards and will each want PIO programs of their own.

The Pico SDK bundled with the Arduino core already provides the allocation API —
verified present in `framework-arduinopico/pico-sdk`:

```c
pio_claim_free_sm_and_add_program(program, &pio, &sm, &offset)
pio_claim_free_sm_and_add_program_for_gpio_range(...)
pio_claim_unused_sm(pio, required)
pio_remove_program(...) / pio_sm_unclaim(...)
```

Switching to these:

- uses **both** PIO blocks instead of only `pio0`
- claims state machines only for devices a board actually has configured, so an
  unconfigured matrix costs nothing
- frees resources on reconfiguration — relevant because `RestartFrame` clears
  board-local config and a fresh setup follows
- fails loudly and locally when PIO is genuinely exhausted, rather than through
  a device that silently never reads

Do this **before** the switch matrix repair in 4.6: the hardcoded allocation is
part of what makes the current code hard to reason about, and the repair should
not be built on top of it.

### 4.8 Support the remaining hardware (`io-boards`)

*Until a board type has actually driven its outputs, mark it unvalidated in
`BoardTypeValidatedOnHardware()`. The host will report an available image for
it but refuse to install it unattended, so an untested pin map cannot reach a
board on its own.*


Three further boards exist in hardware and are intended to be supported. They
are recorded here because they change what counts as dead code and because they
drive the PIO work above.

| Board | Function |
|---|---|
| `IO_16x8_matrix` | 16 inputs × 8 signal outputs — a **switch matrix** for an original playfield harness, diodes and cabling included. Also usable as 16 direct inputs plus 8 low-power outputs. |
| `Out_8x10` | 8 high-side × 10 low-side — a **lamp matrix** for driving an original lamp matrix with LEDs. Also usable as plain high-side and low-side outputs. |
| `Opto_16` | opto-isolated inputs. |

All three carry an RP2040 and an ADM3483, so they join the same v2 bus and
`config-tool` already knows `Out_8x10`.

**Status:** firmware, host validation and the config-tool board types for all
three are written and covered by host-side tests. `Opto_16` has run in a machine
and is validated; the other two have not run on hardware yet and stay
unvalidated. What to check on a bench is listed under "Board Types" in
`io-boards/AGENTS.md`. `config-tool` authors a lamp matrix as
`lamp_matrix` and `lamp_matrix_lamp` content and exports it as `lampMatrix`.
`ppuc-pinmame` compares each board's reported type with the configured one
before configuring anything and refuses to start on a mismatch. Still open:
listing lamp matrix lamps in the game's board overview, and wizard allocation
onto the two matrix boards.

`SwitchMatrix8x16.pio` (`columns8x16_pio`) is gone. It strobed GPIO 3-10, which
are inputs on the real board; `SwitchMatrixPIO/StrobedMatrix8x16.pio` replaces
it. `IO_16_8_1` keeps its own 4-column programs unchanged.

### 4.9 Genuinely obsolete or stale

Much shorter than it first appeared, once 4.8 is taken into account:

- **`CrossLinkDebugger` is inert.** Both listener registrations in `main.cpp`
  are commented out, so `active` is never set and every `debug()` call is a
  no-op behind that flag. Either delete it or make it usable — as written, it
  prints per event with `rp2040.idleOtherCore()` around blocking USB writes and
  formats into a 1024-byte stack buffer, so anyone re-enabling it would get
  behaviour far worse than the debug DIP switch. See 4.2b.
- **The `*.ino` rule in `io-boards/AGENTS.md` is stale.** It instructs readers
  to ignore legacy `*.ino` files in the repository root; `git ls-files` shows
  none are tracked. Remove the instruction.

An asymmetry worth confirming rather than assuming: `SwitchesPIO/` provides only
*ActiveLow* variants (4/8/16 switches), while `SwitchMatrixPIO/` provides both
polarities. Dedicated switches therefore appear to support active-low wiring
only, which is undocumented either way.

### 4.10 Device types deferred until a real conversion (Road Show)

Building the Road Show project (`PPUC_Game_Road_Show/GAPS.md`, its device table)
found moving parts PPUC cannot model as devices today. **Deferred on purpose**:
they are decided when a real Road Show is converted to PPUC, on the machine,
not on paper. Other solutions may turn up, and some may be done as PWM features
on the io-boards. Until then the Lua rules and cautious maximum pulse times
cover them, less exactly.

- **Bulldozer**: a motor that runs to one of two position switches (optos 15
  and 12), stops 1.31 s at each in a cycle, with a 10.2 s watchdog and
  "broken" after four timeouts. The board has stop switches (closing edge, any
  of two), but no target, no watchdog and no event back to the rules; the Lua
  (`devices.lua`) does it as exact as its tick.
- **Red's and Ted's jaws**: an H-bridge pair, power plus direction, 0.33 s
  against the end stop, no feedback. Today two plain motor outputs bounded at
  400 ms; a device would switch both together and limit the current.
- **Shaker**: patterns of 82 ms pulses. A shaker output exists but is driven by
  the effects engine only; the ROM's and the rules' commands do not reach it,
  and no pulse limit bounds it (flasher bulbs got theirs in 0.5.12, the shaker
  waits for this).
- **Diverters and the lock-up pin**: a re-trigger that extends the hold, and an
  explicit release (the rules have `kit.hw.hold`).

The cool-down per coil (the eyes, the lids) was not deferred: it is 2.3b.

## Phase 5 — Hygiene

- Delete stale feature branches (`v2*`, `lua*`, `interceptor`, …) left from the
  v2 bring-up. `switch_matrix_refactoring` was merged into `io-boards` `main`
  and can go.
- Decide the fate of the `Out_8x10` board: `config-tool` knows it,
  `platformio.ini` does not build it.
- Consider stub files at the old `INTERCEPTOR.md` / `RULES_AND_EFFECTS.md`
  paths if external links to them exist — GitHub does not redirect moved files.

---

## Sequencing and dependencies

```
Phase 1  harness ─────┬─→ Phase 2  safety invariants
                      ├─→ Phase 3  conformance + libppuc tests
                      └─→ Phase 4.1/4.3  diagnostics

Phase 2.2  needs the dual-winding YAML field decision first
Phase 2.3  needs real-machine validation on a modern title
Phase 4.2  deferred until after the bus measurement
Phase 5    independent, any time
```

Phase 1 gates everything else and is the only hard ordering constraint. Within
Phases 2–4 the items are largely independent and can be reordered freely.

---

## Decisions needed before starting

1. ~~**Test frameworks**~~ — **decided: doctest + Unity.**
2. **Dual-winding/EOS field name** — `dualWinding: true` (+ optional
   `eosSwitch`)?
3. **Validator severity** — warn for one release, then error? Or error
   immediately?
4. ~~**Existing game configs**~~ — largely resolved: `ppuc_games` has not been
   migrated to the config-tool's game-folder export yet, and the T2 config is
   old. Both are being regenerated from the real machines. So the coil
   validator should be written against the *new* exports rather than the
   current ones, and there is little point fixing YAML that is about to be
   replaced.
5. **Scope of first delivery** — Phase 1 alone, so the harness can be reviewed
   before tests are written against it? Or Phase 1 + 2.1 together, so the first
   real safety test lands with it?
6. **Priority of 4.2b (non-intrusive diagnostics)** — listed in Phase 4, but
   there is now a strong argument for Phase 2. Three reasons: the watchdog being
   disabled in debug mode is a safety asymmetry; the inability to observe runtime
   health without perturbing it will obstruct the reset/restart work; and the
   reset-surviving buffer is the *only* instrument that can see what a wedged
   board was doing before it stopped. **Recommendation: raise to Phase 2.**

*Recommendation for (5): Phase 1 plus 2.1. A harness with no tests in it is hard
to evaluate, and the pulse-envelope tests are the ones most worth having.*

---

## Explicitly not in scope

- Any change to transport timing or `switchReplyDelayUs`
- The 250 kbps baud change
- Sequence validation, heartbeat frames, error frames
- Reset/restart robustness work — needs hardware
- Hardware-in-the-loop testing
- Multiball, motors, magnets
