#!/bin/bash
# Smoke test of the PPUC AppImage (platforms/linux/appimage/build.sh): each
# command of its AppRun starts, and ppuc-bus finds the boards of the bundled
# board simulator and plans their update from the bundled firmware.
#
# Usage: tools/test-appimage.sh <PPUC-*.AppImage>
#
# Runs the image with --appimage-extract-and-run, so it needs no FUSE (CI
# runners and containers have none). Needs no display.

set -euo pipefail

if [ $# -ne 1 ]; then
  echo "Usage: $0 <PPUC-*.AppImage>" >&2
  exit 2
fi
IMAGE=$(readlink -f "$1")
WORK=$(mktemp -d)
SIM_PID=""
cleanup() {
  if [ -n "${SIM_PID}" ]; then
    kill -TERM -- "-${SIM_PID}" 2>/dev/null || true
    wait "${SIM_PID}" 2>/dev/null || true
  fi
  rm -rf "${WORK}"
}
trap cleanup EXIT

run() {
  "${IMAGE}" --appimage-extract-and-run "$@"
}
fail() {
  echo "FAIL: $*" >&2
  exit 1
}

echo "== help"
run help | tee "${WORK}/help.txt"
grep -q "io-sim" "${WORK}/help.txt" || fail "help does not list the commands"

# Every library of the programs is there: --help needs them all loaded.
echo "== ppuc-pinmame --help (the default command)"
run --help > "${WORK}/pinmame.txt" 2>&1 || fail "ppuc-pinmame --help: $(tail -n 5 "${WORK}/pinmame.txt")"
grep -q -- "--firmware-path" "${WORK}/pinmame.txt" || fail "ppuc-pinmame --help says nothing of --firmware-path"
echo "== ppuc-bus --version"
run bus --version || fail "ppuc-bus --version"
for command in menu backbox; do
  echo "== ppuc-${command} --help"
  # Their --help may end non-zero; what counts is that they start at all.
  run "${command}" --help > "${WORK}/${command}.txt" 2>&1 || true
  if grep -qE "error while loading shared libraries|not found|GLIBC" "${WORK}/${command}.txt"; then
    fail "ppuc-${command}: $(head -n 3 "${WORK}/${command}.txt")"
  fi
done

echo "== firmware-path"
FIRMWARE=$(run firmware-path)
case "${FIRMWARE}" in
  */firmware) ;;
  *) fail "firmware-path printed '${FIRMWARE}'" ;;
esac

# The simulator in a process group of its own: --appimage-extract-and-run
# keeps the runtime as the parent of AppRun's program, and both must go.
echo "== io-sim and bus scan"
SOCKET="${WORK}/sim.sock"
setsid "${IMAGE}" --appimage-extract-and-run io-sim --boards 0:IO_16_8_1,3:Opto_16 --socket "${SOCKET}" \
  > "${WORK}/sim.log" 2>&1 &
SIM_PID=$!
for _ in $(seq 1 100); do
  grep -q READY "${WORK}/sim.log" 2>/dev/null && break
  kill -0 "${SIM_PID}" 2>/dev/null || fail "the simulator ended: $(cat "${WORK}/sim.log")"
  sleep 0.2
done
grep -q READY "${WORK}/sim.log" || fail "the simulator did not get ready: $(cat "${WORK}/sim.log")"

run bus -s "sim:${SOCKET}" scan 2>"${WORK}/bus.err" | tee "${WORK}/scan.txt" \
  || fail "bus scan: $(tail -n 5 "${WORK}/bus.err")"
grep -q "board=0 responded=true type=IO_16_8_1" "${WORK}/scan.txt" || fail "scan did not find board 0 (IO_16_8_1)"
grep -q "board=3 responded=true type=Opto_16" "${WORK}/scan.txt" || fail "scan did not find board 3 (Opto_16)"
grep -q "board=1 responded=false" "${WORK}/scan.txt" || fail "scan found a board 1 that is not there"

# No --firmware-path: ppuc-bus takes the AppImage's own firmware folder.
echo "== bus plan, from the bundled firmware"
if [ "${PPUC_APPIMAGE_NO_FIRMWARE:-0}" = "1" ]; then
  echo "skipped: PPUC_APPIMAGE_NO_FIRMWARE=1"
  echo "PASS: ${IMAGE}"
  exit 0
fi
run bus -s "sim:${SOCKET}" plan 2>"${WORK}/bus.err" | tee "${WORK}/plan.txt" \
  || fail "bus plan: $(tail -n 5 "${WORK}/bus.err")"
for board in 0 3; do
  grep -qE "^plan id=0 board=${board} decision=[A-Za-z]+ .*image=.*/firmware/[A-Za-z0-9_]+-[0-9.]+(\+[0-9a-f]+)?\.uf2" \
    "${WORK}/plan.txt" || fail "plan did not take board ${board}'s image from the bundled firmware"
done

echo "PASS: ${IMAGE}"
