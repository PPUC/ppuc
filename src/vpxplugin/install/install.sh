#!/bin/sh
#
# Installs the PPUC plugin into Visual Pinball X: copies the ppuc folder beside
# this script into the plugins folder of VPX's settings folder and switches it
# on in that folder's VPinballX.ini, with VPX's own PUP and AltSound plugins,
# which PPUC games use.
#
# On macOS this is install.command: double-click it in the Finder. Elsewhere:
#   sh install.sh [<VPX settings folder>]
# Without an argument the settings folder is VPX's usual one, the newest
# version folder in ~/Library/Application Support/VPinballX (macOS) or
# ~/.local/share/VPinballX (Linux). Give one when VPX is started with -PrefPath.
#
# VPX's own app is left alone: on macOS it is signed, and a plugin put into it
# would break that.

set -eu

# The oldest VPX the plugin runs in: it uses VPX's SDL and plugin API at the
# revision ppuc builds against (VPINBALL_SHA in platforms/config.sh).
minimum_vpx="10.9"

fail() {
   echo ""
   echo "The PPUC plugin was NOT installed: $1"
   exit 1
}

here="$(cd "$(dirname "$0")" && pwd -P)"
source_dir="${here}/ppuc"
[ -f "${source_dir}/plugin.cfg" ] || fail "there is no ppuc folder with a plugin.cfg beside this script (${here})."

if [ "$#" -gt 0 ]; then
   prefs="$1"
   [ -d "${prefs}" ] || fail "${prefs} is not a folder."
else
   case "$(uname -s)" in
      Darwin) base="${HOME}/Library/Application Support/VPinballX" ;;
      *) base="${XDG_DATA_HOME:-${HOME}/.local/share}/VPinballX" ;;
   esac
   # VPX keeps one settings folder per minor version (10.8, 10.9, ...) and
   # makes it the first time that version starts. Making it here would skip
   # what VPX does on that first start, so it has to exist.
   version="$(for d in "${base}"/[0-9]*.[0-9]*; do
                 [ -d "${d}" ] && basename "${d}"
              done | sort -t. -k1,1n -k2,2n | tail -n 1)"
   [ -n "${version}" ] || fail "Visual Pinball X has no settings folder in ${base} yet. Start Visual Pinball X once, quit it, and run this again."
   prefs="${base}/${version}"
   newest="$(printf '%s\n%s\n' "${version}" "${minimum_vpx}" | sort -t. -k1,1n -k2,2n | tail -n 1)"
   if [ "${newest}" != "${version}" ]; then
      fail "the PPUC plugin needs Visual Pinball X ${minimum_vpx} or newer, and the newest one that has run here is ${version} (${prefs}). Install a newer Visual Pinball X, start it once, quit it, and run this again."
   fi
fi

# VPX writes its VPinballX.ini when it quits, over what this changes.
if pgrep -x 'VPinballX(_BGFX|_GL)?' >/dev/null 2>&1; then
   fail "Visual Pinball X is running. Quit it and run this again."
fi

echo "Installing the PPUC plugin into ${prefs}"

plugins="${prefs}/plugins"
mkdir -p "${plugins}"
rm -rf "${plugins}/ppuc"
cp -R "${source_dir}" "${plugins}/ppuc"
if [ "$(uname -s)" = "Darwin" ]; then
   # A downloaded zip marks every file in it as quarantined, and macOS refuses
   # to load a quarantined library that Apple has not notarized.
   xattr -dr com.apple.quarantine "${plugins}/ppuc" 2>/dev/null || true
fi
echo "  copied to ${plugins}/ppuc"

ini="${prefs}/VPinballX.ini"
if [ -f "${ini}" ]; then
   cp "${ini}" "${ini}.bak"
   echo "  kept the previous settings as ${ini}.bak"
else
   : >"${ini}.bak"
fi
# The settings, each set in its section, the section added where it is
# missing. VPX writes every setting it knows with an empty value for its
# default, so the line is usually there already.
# - PPUC, PUP and AltSound switched on.
# - PPUC's scoreboard drawn before PUP's and B2S's renderers on the Backglass
#   and ScoreView windows. VPX gives every renderer priority 0 and keeps the
#   order the plugins answered in for a tie, which is the order it found their
#   folders in: on Linux PUP's often comes first, and its scene takes the
#   window without the scoreboard (docs/VPX_PLUGIN.md). 100 is VPX's highest.
awk -v settings="Plugin.PPUC|Enable|1;Plugin.PUP|Enable|1;Plugin.AltSound|Enable|1;Backglass|Priority.PPUC_Scoreboard|100;ScoreView|Priority.PPUC_Scoreboard|100" '
   BEGIN {
      n = split(settings, list, ";")
      for (i = 1; i <= n; i++) { split(list[i], part, "|"); sec[i] = part[1]; key[i] = part[2]; val[i] = part[3] }
   }
   function close_section(   i) {
      for (i = 1; i <= n; i++) if (sec[i] == current && !done[i]) { print key[i] " = " val[i]; done[i] = 1 }
   }
   /^\[[^]]*\][ \t\r]*$/ {
      close_section()
      current = $0
      sub(/^\[/, "", current)
      sub(/\][ \t\r]*$/, "", current)
      seen[current] = 1
      print
      next
   }
   {
      name = $0
      if (index(name, "=") > 0) {
         sub(/=.*/, "", name)
         gsub(/^[ \t]+|[ \t]+$/, "", name)
         for (i = 1; i <= n; i++) {
            if (sec[i] == current && key[i] == name) {
               if (!done[i]) { print key[i] " = " val[i]; done[i] = 1 }
               next
            }
         }
      }
      print
   }
   END {
      close_section()
      for (i = 1; i <= n; i++) {
         if (!(sec[i] in seen)) {
            print ""
            print "[" sec[i] "]"
            for (j = i; j <= n; j++) if (sec[j] == sec[i]) { print key[j] " = " val[j]; done[j] = 1 }
            seen[sec[i]] = 1
         }
      }
   }' "${ini}.bak" >"${ini}.new"
mv "${ini}.new" "${ini}"
echo "  switched on the PPUC, PUP and AltSound plugins in ${ini}"
echo "  and put PPUC's scoreboard first on the Backglass and ScoreView windows"

echo ""
echo "Done. Start Visual Pinball X and play a table with PPUC."
