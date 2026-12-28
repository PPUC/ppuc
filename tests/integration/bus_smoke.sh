#!/usr/bin/env bash
#
# ppuc-bus on io-boards' board simulator: what the config tool does with the
# boards, without a game and without hardware (docs/PPUC_BUS.md). Checked:
#
#   - a scan finds the simulated boards with their type and firmware
#   - the update plan follows the rules (newer: update, older: only with the
#     downgrade flag), and an update goes through and the board comes back
#     saying it started for a firmware update
#   - the bench fires a coil for at most its maxPulseTime and the board drives
#     the coil's pin, and refuses a second coil while one is on
#
# Exits 77 (skip) without ppuc-bus, the simulator or python3.
#
# The game's YAML is in block style: the simulator reads no flow style.
#
# Overrides: PPUC_BUS (ppuc-bus), PPUC_IO_SIM (folder with ppuc-io-sim),
# PPUC_SIM_KEEP (keep the logs).

set -u

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
BUS="${PPUC_BUS:-${ROOT}/ppuc/ppuc-bus}"
SIM_DIR="${PPUC_IO_SIM:-${ROOT}/ppuc/sim}"

if [ ! -x "${BUS}" ]; then
   echo "SKIP: no ppuc-bus at ${BUS}; run ./build.sh first"
   exit 77
fi
if [ ! -x "${SIM_DIR}/ppuc-io-sim" ]; then
   echo "SKIP: no board simulator in ${SIM_DIR} (io-boards sim/build.sh, or PPUC_IO_SIM)"
   exit 77
fi
if ! command -v python3 >/dev/null; then
   echo "SKIP: needs python3"
   exit 77
fi

WORK="$(mktemp -d -t ppuc_bus_smoke.XXXXXX)" || { echo "mktemp failed" >&2; exit 1; }
cleanup() {
   [ -n "${SIM_PID:-}" ] && kill "${SIM_PID}" 2>/dev/null
   wait 2>/dev/null
   if [ -n "${PPUC_SIM_KEEP:-}" ]; then echo "     logs in ${WORK}"; else rm -rf "${WORK}"; fi
}
trap cleanup EXIT

mkdir -p "${WORK}/game" "${WORK}/firmware"
cat >"${WORK}/game/io-boards.yaml" <<'EOF'
ppucVersion: 1
rom: bustest
serialPort: unused
platform: WPC
debug: false
coinDoorClosedSwitch: 22
gameOnSolenoid: 25
boardFlippers: true
boards:
  -
    number: 1
    type: IO_16_8_1
    pollEvents: true
  -
    number: 2
    type: Opto_16
    pollEvents: true
switches:
  -
    description: 'START BUTTON'
    number: 11
    board: 1
    port: 3
    debounce: 5
    debounceMode: standard
  -
    description: 'COIN DOOR CLOSED'
    number: 22
    board: 2
    port: 3
    debounce: 5
    debounceMode: standard
pwmOutput:
  -
    description: 'Outhole Kicker'
    board: 1
    port: 19
    number: 7
    power: 255
    minPulseTime: 20
    maxPulseTime: 120
    holdPower: 0
    holdPowerActivationTime: 0
    fastFlipSwitch: 0
    type: solenoid
  -
    description: 'Knocker'
    board: 1
    port: 20
    number: 8
    power: 255
    minPulseTime: 20
    maxPulseTime: 40
    holdPower: 0
    holdPowerActivationTime: 0
    fastFlipSwitch: 0
    type: solenoid
  -
    description: 'Left Flipper'
    board: 1
    port: 22
    number: 9
    power: 176
    minPulseTime: 0
    maxPulseTime: 40
    holdPower: 51
    holdPowerActivationTime: 30
    fastFlipSwitch: 11
    type: coil
  -
    description: 'Game On'
    board: 1
    port: 21
    number: 25
    power: 255
    minPulseTime: 0
    maxPulseTime: 0
    holdPower: 255
    holdPowerActivationTime: 0
    fastFlipSwitch: 0
    type: relay
EOF

"${SIM_DIR}/ppuc-io-sim" --config "${WORK}/game/io-boards.yaml" --socket "${WORK}/bus.sock" \
   >"${WORK}/sim.out" 2>"${WORK}/sim.err" &
SIM_PID=$!
for _ in $(seq 1 50); do
   grep -q READY "${WORK}/sim.out" 2>/dev/null && break
   sleep 0.1
done

python3 - "${BUS}" "${WORK}" <<'EOF'
import json, os, socket, struct, subprocess, sys, threading, time
bus, work = sys.argv[1], sys.argv[2]
port = "sim:" + work + "/bus.sock"

# Two RP2040 UF2 images of 20 blocks: one version up, one down.
def uf2(path):
    blocks = [bytes((i * 7 + n) & 255 for i in range(256)) for n in range(20)]
    with open(path, "wb") as f:
        for n, b in enumerate(blocks):
            f.write(struct.pack("<IIIIIIII", 0x0A324655, 0x9E5D5157, 0x2000, 0x10000000 + n * 256,
                                256, n, len(blocks), 0xE48BFF56) + b + bytes(220) +
                    struct.pack("<I", 0x0AB16F30))
uf2(work + "/firmware/IO_16_8_1-99.0.0.uf2")
uf2(work + "/older.uf2")
os.rename(work + "/older.uf2", work + "/IO_16_8_1-0.0.1.uf2")

state = socket.socket(socket.AF_UNIX)
state.connect(work + "/bus.sock.state")
state.sendall(b'{"cmd":"subscribe"}\n')
events = []
def watch():
    buf = b""
    while True:
        data = state.recv(65536)
        if not data:
            return
        buf += data
        *lines, buf = buf.split(b"\n")
        events.extend(lines)
threading.Thread(target=watch, daemon=True).start()

p = subprocess.Popen([bus, "-s", port, "--json"], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                     stderr=open(work + "/bus.err", "w"), text=True, bufsize=1)
answers = []
def ask(cmd, until="done", timeout=90):
    cmd["id"] = len(answers) + 1
    p.stdin.write(json.dumps(cmd) + "\n")
    p.stdin.flush()
    got = []
    end = time.time() + timeout
    while time.time() < end:
        line = p.stdout.readline()
        if not line:
            break
        ev = json.loads(line)
        got.append(ev)
        if ev.get("id") == cmd["id"] and ev["ev"] in (until, "error"):
            break
    answers.append(got)
    return got

fail = 0
def check(name, ok):
    global fail
    print(("ok   " if ok else "FAIL ") + name)
    fail |= not ok

assert json.loads(p.stdout.readline())["ev"] == "ready"
boards = [e for e in ask({"cmd": "scan"}) if e["ev"] == "board" and e["responded"]]
check("scan finds boards 1 and 2", [b["board"] for b in boards] == [1, 2])
check("with type and firmware", boards and boards[0]["type"] == "IO_16_8_1" and boards[0]["firmware"])

plan = {e["board"]: e["decision"] for e in
        ask({"cmd": "plan", "firmwarePath": work + "/firmware"}) if e["ev"] == "plan"}
check("plan: update for the IO_16_8_1, no image for the Opto_16",
      plan == {1: "update", 2: "noImage"})
older = work + "/IO_16_8_1-0.0.1.uf2"
check("an older image needs the downgrade flag",
      any(e["ev"] == "error" for e in ask({"cmd": "update", "board": 1, "image": older})))

update = ask({"cmd": "update", "board": 1, "firmwarePath": work + "/firmware"})
progress = [e for e in update if e["ev"] == "progress"]
check("update reports progress to the end",
      progress and progress[-1]["sent"] == progress[-1]["total"])
check("update succeeds", any(e["ev"] == "updated" and e["ok"] for e in update))
back = [e for e in update if e["ev"] == "back"]
check("the board comes back after a firmware update",
      back and back[0]["lastStart"] == "firmware update")

bench = ask({"cmd": "bench", "gameFolder": work + "/game"})
check("the bench configures the game's boards", any(e["ev"] == "bench" for e in bench))
# The coin door closed, or the boards keep high power off and drive no coil.
state.sendall(b'{"cmd":"switch","number":22,"closed":true}\n')
time.sleep(0.5)
mark = len(events)
coil = ask({"cmd": "coil", "number": 7, "pulseMs": 1000})
check("a coil pulse is cut to its maxPulseTime or 100 ms",
      any(e["ev"] == "coil" and e["pulseMs"] == 100 and e["limited"] for e in coil))
check("a second coil waits", any(e["ev"] == "error" for e in ask({"cmd": "coil", "number": 8})))
time.sleep(0.6)
pins = [json.loads(l) for l in events[mark:] if b'"ev":"pin"' in l]
coil_pin = [e for e in pins if e.get("board") == 1 and e.get("pin") == 19 and e.get("value", 0) > 0]
check("the board drove the coil's pin", len(coil_pin) >= 1)
# The boards take no coil command for a flipper of their own; a coil test has to.
mark = len(events)
ask({"cmd": "coil", "number": 9})
time.sleep(0.4)
flipper = [json.loads(l) for l in events[mark:] if b'"ev":"pin"' in l]
check("the bench fires a flipper the boards drive",
      any(e.get("pin") == 22 and e.get("value", 0) > 0 for e in flipper))
ask({"cmd": "close"})
p.stdin.close()
p.wait(timeout=10)
if fail:
    open(work + "/events.log", "wb").write(b"\n".join(events))
    for a in answers: print(json.dumps(a)[:400])
sys.exit(1 if fail else 0)
EOF
