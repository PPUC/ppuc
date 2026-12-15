#!/usr/bin/env bash
#
# Checks that VPX's PPUC plugin, as staged for a player (ppuc_stage_vpx_plugin,
# platforms/vpx-plugin.sh), loads on a computer that has VPX and nothing else.
# Every library the plugin and the libraries beside it need must be
#   - in the plugin's own folder,
#   - one VPX ships in its own folder (not in another plugin's), or
#   - part of the operating system.
# A library found only on the build machine fails the check: a player's VPX
# would not load the plugin (libSDL3_image on Linux was one, found by a tester
# who copied PUP's).
#
# Reads the binaries' own lists (readelf -d, otool -L, dumpbin /dependents)
# rather than ldd, which resolves against the build machine's libraries.
#
# Usage: tools/check-vpx-plugin-deps.sh [<staged folder>]   (default ppuc/vpx-plugins)
#        the folder holding ppuc/, as CI uploads it

set -u

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)"
STAGED="$(cd "${1:-${ROOT}/ppuc/vpx-plugins}" && pwd -P)"
PLUGIN_DIR="${STAGED}/ppuc"

if [ ! -f "${PLUGIN_DIR}/plugin.cfg" ]; then
   echo "::error title=VPX plugin dependencies::no plugin in ${PLUGIN_DIR}"
   exit 1
fi

failures=0
fail() {
   echo "::error title=VPX plugin dependencies::$1"
   echo "  FAIL: $1"
   failures=$((failures + 1))
}

# What VPX keeps in its own folder (its make/CMakeLists_app.txt). SDL3_image is
# not among them on Linux and Windows: there VPX ships it only in plugins/pup
# and plugins/flexdmd, so the PPUC plugin brings its own.
case "$(uname -s)" in
   Darwin)
      kind=macos
      VPX_LIBS="libSDL3.0.dylib libSDL3_image.0.dylib libSDL3_ttf.0.dylib"
      ;;
   MINGW*|MSYS*|CYGWIN*)
      kind=windows
      VPX_LIBS="SDL364.dll SDL3_ttf64.dll SDL3.dll SDL3_ttf.dll"
      ;;
   *)
      kind=linux
      VPX_LIBS="libSDL3.so.0 libSDL3_ttf.so.0"
      ;;
esac

in_list() { # $1 name, $2 list (case-insensitive on Windows)
   local name="$1" item
   for item in $2; do
      if [ "${kind}" = "windows" ]; then
         [ "$(echo "${item}" | tr '[:upper:]' '[:lower:]')" = "$(echo "${name}" | tr '[:upper:]' '[:lower:]')" ] && return 0
      else
         [ "${item}" = "${name}" ] && return 0
      fi
   done
   return 1
}

in_plugin_folder() { # $1 name
   if [ "${kind}" = "windows" ]; then
      [ -n "$(find "${PLUGIN_DIR}" -maxdepth 1 -iname "$1" | head -1)" ]
   else
      [ -e "${PLUGIN_DIR}/$1" ]
   fi
}

# The C/C++ runtime and system libraries every Linux has.
linux_system() {
   case "$1" in
      libc.so.*|libm.so.*|libdl.so.*|libpthread.so.*|librt.so.*|ld-linux*.so.*|libstdc++.so.*|libgcc_s.so.*) return 0 ;;
   esac
   return 1
}

# Windows' own DLLs. The Visual C++ runtime (vcruntime, msvcp, concrt) is not
# one: it is there only where the Redistributable was installed, so the plugin
# links it in (CMakeLists.txt, MSVC_RUNTIME_LIBRARY). The Universal CRT
# (ucrtbase, api-ms-win-crt-*) is part of Windows 10 and later.
windows_system() {
   local lower
   lower="$(echo "$1" | tr '[:upper:]' '[:lower:]')"
   case "${lower}" in
      vcruntime*|msvcp*|concrt*|vccorlib*|libstdc++*|libgcc*|libwinpthread*) return 1 ;;
      api-ms-win-*|ext-ms-win-*) return 0 ;;
   esac
   # NTFS ignores the case of the name.
   [ -f "/c/Windows/System32/$1" ]
}

# Visual Studio's dumpbin, found as platforms/vpx-plugin.sh finds lib.exe.
DUMPBIN=""
if [ "${kind}" = "windows" ]; then
   VSWHERE="/c/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe"
   DUMPBIN="$("${VSWHERE}" -latest -products '*' -find 'VC/Tools/MSVC/**/bin/Hostx64/x64/dumpbin.exe' | head -1 | tr -d '\r')"
   if [ -z "${DUMPBIN}" ]; then
      echo "::error title=VPX plugin dependencies::cannot find Visual Studio's dumpbin.exe"
      exit 1
   fi
   DUMPBIN="$(cygpath -u "${DUMPBIN}")"
fi

# The libraries a binary needs, one name per line.
needed() { # $1 binary
   case "${kind}" in
      linux)
         readelf -d "$1" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p'
         ;;
      macos)
         # The first line names the file, the second, for a library, its own
         # install name.
         otool -L "$1" | tail -n +2 | awk '{ print $1 }' | grep -v "^$(otool -D "$1" | tail -n +2 | head -1)\$"
         ;;
      windows)
         "${DUMPBIN}" -NOLOGO -DEPENDENTS "$(cygpath -w "$1")" | tr -d '\r' |
            sed -n 's/^[[:space:]]\{1,\}\([^[:space:]]*\.[dD][lL][lL]\)[[:space:]]*$/\1/p'
         ;;
   esac
}

case "${kind}" in
   linux) pattern=(-name '*.so' -o -name '*.so.*') ;;
   macos) pattern=(-name '*.dylib') ;;
   windows) pattern=(-iname '*.dll') ;;
esac
# Links (libSDL3_image.so -> .so.0 -> the file) are checked once, as the file.
binaries="$(find "${PLUGIN_DIR}" -maxdepth 1 -type f \( "${pattern[@]}" \) | sort)"
if [ -z "${binaries}" ]; then
   fail "no libraries in ${PLUGIN_DIR}"
fi

checked=0
while IFS= read -r binary; do
   [ -n "${binary}" ] || continue
   echo "$(basename "${binary}"):"
   while IFS= read -r dep; do
      [ -n "${dep}" ] || continue
      checked=$((checked + 1))
      case "${kind}" in
         linux)
            if in_plugin_folder "${dep}"; then where="beside the plugin"
            elif in_list "${dep}" "${VPX_LIBS}"; then where="VPX's"
            elif linux_system "${dep}"; then where="system"
            else fail "$(basename "${binary}") needs ${dep}, which is neither beside it, nor VPX's, nor the system's"; continue
            fi
            ;;
         macos)
            case "${dep}" in
               /usr/lib/*|/System/Library/*) where="system" ;;
               @rpath/*|@loader_path/*)
                  name="${dep##*/}"
                  if in_plugin_folder "${name}"; then where="beside the plugin"
                  elif in_list "${name}" "${VPX_LIBS}"; then where="VPX's (Contents/Frameworks)"
                  else fail "$(basename "${binary}") needs ${dep}, which is neither beside it nor in VPX's Frameworks"; continue
                  fi
                  ;;
               *) fail "$(basename "${binary}") needs ${dep} by an absolute path outside the system"; continue ;;
            esac
            ;;
         windows)
            if in_plugin_folder "${dep}"; then where="beside the plugin"
            elif in_list "${dep}" "${VPX_LIBS}"; then where="VPX's"
            elif windows_system "${dep}"; then where="system"
            else fail "$(basename "${binary}") needs ${dep}, which is neither beside it, nor VPX's, nor Windows'"; continue
            fi
            ;;
      esac
      echo "  ok: ${dep} (${where})"
   done <<< "$(needed "${binary}")"
done <<< "${binaries}"

if [ "${checked}" = "0" ]; then
   fail "read no dependencies at all (readelf/otool/dumpbin output not understood?)"
fi
if [ "${failures}" != "0" ]; then
   echo "${failures} dependencies the plugin cannot count on"
   exit 1
fi
echo "Every library the plugin needs is beside it, VPX's or the system's."
