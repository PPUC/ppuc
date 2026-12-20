#!/usr/bin/env bash
#
# ppuc-pinmame on io-boards' board simulator, with a ROM-less (script engine)
# Lua game, no ROM and no hardware.
#
# The simulator is the firmware of the IO boards built for the host, one
# process per board, behind a simulated RS485 bus (io-boards
# docs/SIMULATOR.md). This runs the whole path a cabinet runs: libppuc
# configures every board over the bus, the run loop sends output frames and
# polls the switch chain, the boards drive their outputs and LED strings.
# Checked:
#
#   - every board of the game answers and takes its configuration
#   - no board refuses a setting, crashes or loses bytes, the bus sees no
#     collision
#   - the attract mode shows on the boards' LED strings
#   - a switch pressed on a simulated board reaches the game
#
# Exits 77 (skip) without the simulator, without a libppuc that can reach it
# (serial port sim:<socket>, libppuc 538bfdf), or without the game.
#
# Overrides: PPUC_BIN, PPUC_IO_SIM (folder with ppuc-io-sim), PPUC_SIM_GAME
# (a game folder; default Dirty Harry's Lua variant exported beside this
# repo), PPUC_SIM_SWITCH (a switch the game has; default 13, Dirty Harry's
# start button), PPUC_SIM_KEEP (keep the logs).

set -u

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
BIN="${PPUC_BIN:-${ROOT}/ppuc/ppuc-pinmame}"
SIM_DIR="${PPUC_IO_SIM:-${ROOT}/ppuc/sim}"
GAME="${PPUC_SIM_GAME:-${ROOT}/../PPUC_Game_Dirty_Harry/out/bench}"
SWITCH="${PPUC_SIM_SWITCH:-13}"
RUN_MS=45000

if [ ! -x "${BIN}" ]; then
   echo "SKIP: no ppuc-pinmame at ${BIN}; run ./build.sh first"
   exit 77
fi
if [ ! -x "${SIM_DIR}/ppuc-io-sim" ]; then
   echo "SKIP: no board simulator in ${SIM_DIR} (io-boards sim/build.sh, or PPUC_IO_SIM)"
   exit 77
fi
if ! grep -aq "Cannot reach the board simulator" "$(dirname "${BIN}")"/libppuc*.* 2>/dev/null &&
   [ -z "${DYLD_LIBRARY_PATH:-}${LD_LIBRARY_PATH:-}" ]; then
   echo "SKIP: this libppuc has no sim: transport; bump LIBPPUC_SHA"
   exit 77
fi
if [ ! -f "${GAME}/io-boards.yaml" ] || [ ! -f "${GAME}/game.yaml" ]; then
   echo "SKIP: no ROM-less game at ${GAME}"
   exit 77
fi
if ! command -v python3 >/dev/null; then
   echo "SKIP: needs python3 for the simulator's state API"
   exit 77
fi

WORK="$(mktemp -d -t ppuc_sim_smoke.XXXXXX)" || { echo "mktemp failed" >&2; exit 1; }
SOCKET="${WORK}/bus.sock"
SIM_PID=""
WATCH_PID=""
cleanup() {
   [ -n "${WATCH_PID}" ] && kill "${WATCH_PID}" 2>/dev/null
   [ -n "${SIM_PID}" ] && kill "${SIM_PID}" 2>/dev/null
   wait 2>/dev/null
   if [ -n "${PPUC_SIM_KEEP:-}" ]; then
      echo "     logs in ${WORK}"
   else
      rm -rf "${WORK}"
   fi
}
trap cleanup EXIT

"${SIM_DIR}/ppuc-io-sim" --config "${GAME}/io-boards.yaml" --socket "${SOCKET}" \
   >"${WORK}/sim.out" 2>"${WORK}/sim.err" &
SIM_PID=$!
for _ in $(seq 1 50); do
   grep -q READY "${WORK}/sim.out" 2>/dev/null && break
   sleep 0.1
done
if ! grep -q READY "${WORK}/sim.out"; then
   echo "FAIL: ppuc-io-sim did not start"
   cat "${WORK}/sim.out" "${WORK}/sim.err"
   exit 1
fi

# Records every event, and presses the switch once the game runs: configuring
# every board of a real game takes a while, at the bus's own pace.
python3 - "${SOCKET}.state" "${SWITCH}" "${WORK}/events.log" "${WORK}/ppuc.log" <<'EOF' &
import os, socket, sys, time
path, switch, out, ppuc_log = sys.argv[1], int(sys.argv[2]), sys.argv[3], sys.argv[4]
s = socket.socket(socket.AF_UNIX)
s.connect(path)
s.sendall(b'{"cmd":"subscribe"}\n')
s.settimeout(0.2)
start = time.time()
started = None
pressed = released = False
with open(out, "w") as log:
    while time.time() - start < 60:
        now = time.time() - start
        if started is None and os.path.exists(ppuc_log):
            with open(ppuc_log, errors="replace") as p:
                if "Game engine started" in p.read():
                    started = now
        if started is not None and not pressed and now > started + 3:
            s.sendall(('{"cmd":"switch","number":%d,"closed":true}\n' % switch).encode())
            pressed = True
            pressed_at = now
        if pressed and not released and now > pressed_at + 0.5:
            s.sendall(('{"cmd":"switch","number":%d,"closed":false}\n' % switch).encode())
            released = True
        try:
            data = s.recv(65536)
            if not data:
                break
            log.write(data.decode())
            log.flush()
        except socket.timeout:
            pass
EOF
WATCH_PID=$!
sleep 0.3

"${BIN}" \
   --game "${GAME}" \
   --serial "sim:${SOCKET}" \
   --no-display --no-sound \
   --debug-switches \
   --exit-after-ms "${RUN_MS}" >"${WORK}/ppuc.log" 2>&1
status=$?
sleep 0.5

fail=0
check() {
   if eval "$2"; then
      echo "ok   $1"
   else
      echo "FAIL $1"
      fail=1
   fi
}

boards=$(grep -c '^Board [0-9]* found\.' "${WORK}/ppuc.log")
expected=$(grep -c '"ev":"boardState".*"state":"running"' "${WORK}/events.log" | head -1)
check "ppuc-pinmame ran and ended (exit ${status})" '[ "${status}" -eq 0 ]'
check "every simulated board answered (${boards} found)" \
   '[ "${boards}" -gt 0 ] && ! grep -q "Missing V2 config ack" "${WORK}/ppuc.log"'
check "no board refused a setting" '! grep -q "\"kind\":\"configRefused\"" "${WORK}/events.log"'
check "no board crashed or lost bytes" \
   '! grep -qE "\"kind\":\"(boardCrashed|uartOverflow)\"" "${WORK}/events.log"'
check "no collision on the bus" '! grep -qE "\"collisions\":[1-9]" "${WORK}/events.log"'
leds=$(grep -c '"ev":"leds"' "${WORK}/events.log")
check "the attract mode shows on the LED strings (${leds} updates)" '[ "${leds}" -gt 10 ]'
check "switch ${SWITCH} pressed on a board reaches the game" \
   'grep -q "Switch updated: #${SWITCH}, 1" "${WORK}/ppuc.log"'

frames=$(grep '"ev":"bus"' "${WORK}/events.log" | grep -o '"outputFramesPerSec":[0-9.]*' |
   cut -d: -f2 | sort -n | tail -1)
chain=$(grep '"ev":"bus"' "${WORK}/events.log" | grep -o '"chainUs":[0-9]*' | cut -d: -f2 |
   sort -n | tail -1)
echo "     bus: up to ${frames:-0} output frames/s, switch chain up to ${chain:-0} us"

if [ "${fail}" -ne 0 ]; then
   echo "--- ppuc-pinmame ---"
   grep -v '^objc' "${WORK}/ppuc.log" | tail -40
   echo "--- findings ---"
   grep '"ev":"finding"' "${WORK}/events.log" | head -20
   exit 1
fi
exit 0
