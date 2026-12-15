#!/usr/bin/env bash
#
# Runs the VPX plugin's installer (src/vpxplugin/install/) as a player would,
# against settings folders made up in a temporary folder, and checks what it
# did. CI runs it on every platform after the build, on the staged
# ppuc/vpx-plugins, so the Windows and Linux installers run at least once
# before a release.
#
# Usage: tools/test-vpx-installer.sh [<staged folder>]   (default ppuc/vpx-plugins)

set -u

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)"
STAGED="$(cd "${1:-${ROOT}/ppuc/vpx-plugins}" && pwd -P)"
WORK="$(mktemp -d)"
trap 'rm -rf "${WORK}"' EXIT

failures=0
check() {
   if eval "$2"; then
      echo "  ok: $1"
   else
      echo "::error title=VPX plugin installer::$1"
      echo "  FAIL: $1"
      failures=$((failures + 1))
   fi
}

# The value of a key in an INI section ("" when there is none).
value_of() { # $1 INI, $2 section, $3 key
   tr -d '\r' <"$1" | awk -v section="[$2]" -v key="$3" '
      /^\[/ { inside = ($0 == section); next }
      inside {
         name = $0
         sub(/=.*/, "", name)
         gsub(/^[ \t]+|[ \t]+$/, "", name)
         if (name == key && index($0, "=") > 0) { sub(/^[^=]*=[ \t]*/, ""); print; exit }
      }'
}
enable_of() { value_of "$1" "$2" Enable; }

if [ -f "${STAGED}/install.ps1" ]; then
   kind=windows
elif [ -f "${STAGED}/install.command" ]; then
   kind=macos
elif [ -f "${STAGED}/install.sh" ]; then
   kind=linux
else
   echo "::error title=VPX plugin installer::no installer in ${STAGED}"
   exit 1
fi
echo "Testing the ${kind} installer in ${STAGED}"

native() {
   if [ "${kind}" = windows ]; then cygpath -w "$1"; else printf '%s' "$1"; fi
}

# Runs the installer with VPX's pref path under $1 (the folder holding
# VPinballX/), and the settings folder $2 when given.
run_installer() {
   local home="$1"
   shift
   case "${kind}" in
      windows)
         APPDATA="$(native "${home}")" powershell.exe -NoProfile -ExecutionPolicy Bypass \
            -File "$(native "${STAGED}/install.ps1")" "$@"
         ;;
      macos)
         mkdir -p "${home}/Library/Application Support"
         [ -d "${home}/VPinballX" ] && mv "${home}/VPinballX" "${home}/Library/Application Support/"
         HOME="${home}" sh "${STAGED}/install.command" "$@"
         ;;
      linux)
         XDG_DATA_HOME="${home}" sh "${STAGED}/install.sh" "$@"
         ;;
   esac
}

settings_of() {
   if [ "${kind}" = macos ]; then
      printf '%s' "$1/Library/Application Support/VPinballX/$2"
   else
      printf '%s' "$1/VPinballX/$2"
   fi
}

echo "- VPX's usual settings folder, the newest of 10.8 and 10.9"
home="${WORK}/usual"
mkdir -p "${home}/VPinballX/10.8" "${home}/VPinballX/10.9"
printf '[Player]\nSound = 1\n\n[Plugin.PUP]\n; Enable: ...\nEnable = \nBGPadLeft = \n\n[Backglass]\nPriority.PUP = 50\nPriority.PPUC_Scoreboard = \n' \
   >"${home}/VPinballX/10.9/VPinballX.ini"
run_installer "${home}" >"${WORK}/out.txt" 2>&1
status=$?
cat "${WORK}/out.txt"
settings="$(settings_of "${home}" 10.9)"
check "it succeeds" '[ "${status}" -eq 0 ]'
check "the plugin is in 10.9/plugins/ppuc" '[ -f "${settings}/plugins/ppuc/plugin.cfg" ]'
check "nothing went into 10.8" '[ ! -e "$(settings_of "${home}" 10.8)/plugins" ]'
for section in Plugin.PPUC Plugin.PUP Plugin.AltSound; do
   check "${section} is switched on" '[ "$(enable_of "${settings}/VPinballX.ini" "${section}")" = 1 ]'
done
for section in Backglass ScoreView; do
   check "PPUC's scoreboard comes first in [${section}]" \
      '[ "$(value_of "${settings}/VPinballX.ini" "${section}" Priority.PPUC_Scoreboard)" = 100 ]'
done
check "PUP's priority stays" '[ "$(value_of "${settings}/VPinballX.ini" Backglass Priority.PUP)" = 50 ]'
check "the other settings stay" 'tr -d "\r" <"${settings}/VPinballX.ini" | grep -q "^BGPadLeft = $"'
check "the old INI is kept as .bak" 'tr -d "\r" <"${settings}/VPinballX.ini.bak" | grep -q "^Enable = $"'
cp "${settings}/VPinballX.ini" "${WORK}/first.ini"
run_installer "${home}" >/dev/null 2>&1
check "a second run changes nothing" 'cmp -s "${WORK}/first.ini" "${settings}/VPinballX.ini"'

echo "- a settings folder given (-PrefPath)"
prefs="${WORK}/prefs"
mkdir -p "${prefs}"
run_installer "${WORK}/none" "$(native "${prefs}")" >/dev/null 2>&1
status=$?
check "it succeeds" '[ "${status}" -eq 0 ]'
check "the plugin is in its plugins/ppuc" '[ -f "${prefs}/plugins/ppuc/plugin.cfg" ]'
check "a new INI switches PPUC on" '[ "$(enable_of "${prefs}/VPinballX.ini" Plugin.PPUC)" = 1 ]'

echo "- only VPX 10.8 has run"
home="${WORK}/old"
mkdir -p "${home}/VPinballX/10.8"
run_installer "${home}" >"${WORK}/out.txt" 2>&1
status=$?
check "it refuses" '[ "${status}" -ne 0 ]'
check "it says why" 'grep -q "needs Visual Pinball X 10.9 or newer" "${WORK}/out.txt"'
check "it installs nothing" '[ ! -e "$(settings_of "${home}" 10.8)/plugins" ]'

echo "- VPX has never run"
home="${WORK}/fresh"
mkdir -p "${home}"
run_installer "${home}" >"${WORK}/out.txt" 2>&1
status=$?
check "it refuses" '[ "${status}" -ne 0 ]'
check "it says to start VPX once" 'grep -q "Start Visual Pinball X once" "${WORK}/out.txt"'

if [ "${failures}" -ne 0 ]; then
   echo "${failures} check(s) failed"
   exit 1
fi
echo "The ${kind} installer works."
