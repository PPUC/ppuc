#!/bin/bash
# Packs the staged ppuc/ tree of a Linux build into one AppImage.
#
# Usage: platforms/linux/appimage/build.sh <x64|aarch64> [output .AppImage]
#
# Run from the repository root after platforms/linux/<arch>/build.sh, with the
# board firmware in ppuc/firmware (CI downloads it there from the firmware
# job). The tree goes in as it is: the programs at the top with their
# libraries beside them ($ORIGIN), plugins/, pinmame-nvram-maps/, lua/,
# espeak-ng-data/, firmware/ and sim/, plus AppRun (the multi-call entry,
# platforms/linux/appimage/AppRun). Libraries the programs need that are
# neither in the tree nor part of every Linux desktop (the exclude list below)
# are copied in from the build machine. libstdc++ goes into compat/, which
# AppRun puts first only where the system's is older.
#
# Environment:
#   APPIMAGETOOL       appimagetool to use; downloaded (pinned, checked) if unset
#   APPIMAGE_RUNTIME   the AppImage runtime to use; likewise
#   PPUC_APPIMAGE_NO_FIRMWARE=1  pack a tree without firmware/ (local tests)

set -euo pipefail

APPIMAGETOOL_VERSION=1.9.1
APPIMAGETOOL_SHA256_X86_64=ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0
APPIMAGETOOL_SHA256_AARCH64=f0837e7448a0c1e4e650a93bb3e85802546e60654ef287576f46c71c126a9158
APPIMAGE_RUNTIME_VERSION=20251108
APPIMAGE_RUNTIME_SHA256_X86_64=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d
APPIMAGE_RUNTIME_SHA256_AARCH64=00cbdfcf917cc6c0ff6d3347d59e0ca1f7f45a6df1a428a0d6d8a78664d87444

# Libraries every Linux system that can run PPUC has, and that must come from
# the system because they are tied to its kernel, drivers or services: glibc,
# the graphics and audio stacks, the display servers, udev and D-Bus. After
# AppImage's excludelist (github.com/AppImage/pkg2appimage), trimmed to what
# the PPUC programs link.
EXCLUDE='^(ld-linux.*|libc|libm|libdl|libpthread|librt|libresolv|libutil|libanl|libnsl|libmvec|libBrokenLocale|libgcc_s|libz|libGL|libGLX|libGLdispatch|libOpenGL|libEGL|libGLESv1_CM|libGLESv2|libgbm|libdrm|libX11|libX11-xcb|libxcb.*|libXau|libXdmcp|libXext|libXrandr|libXrender|libXcursor|libXfixes|libXi|libXss|libXtst|libXinerama|libxkbcommon|libwayland-.*|libdecor-0|libasound|libpulse|libpulse-simple|libjack|libpipewire-0\.3|libsndio|libudev|libsystemd|libdbus-1|libfontconfig|libfreetype|libexpat|libuuid)\.so(\..*)?$'

usage() {
  echo "Usage: $0 <x64|aarch64> [output .AppImage]" >&2
  exit 2
}

[ $# -ge 1 ] || usage
ARCH=$1
case "${ARCH}" in
  x64) APPIMAGE_ARCH=x86_64 ;;
  aarch64) APPIMAGE_ARCH=aarch64 ;;
  *) usage ;;
esac

ROOT=$(pwd)
STAGE="${ROOT}/ppuc"
if [ ! -x "${STAGE}/ppuc-pinmame" ]; then
  echo "No ${STAGE}/ppuc-pinmame: run platforms/linux/${ARCH}/build.sh first." >&2
  exit 1
fi
if ! ls "${STAGE}"/firmware/*.uf2 >/dev/null 2>&1 && [ "${PPUC_APPIMAGE_NO_FIRMWARE:-0}" != "1" ]; then
  echo "No board firmware in ${STAGE}/firmware: an AppImage without it cannot update the boards." >&2
  echo "Build it (PPUC_BUILD_FIRMWARE=1) or set PPUC_APPIMAGE_NO_FIRMWARE=1." >&2
  exit 1
fi
if [ ! -x "${STAGE}/sim/ppuc-io-sim" ]; then
  echo "WARNING: no board simulator in ${STAGE}/sim; the AppImage's io-sim command will be missing" >&2
fi

VERSION=$(
  major=$(grep -Eo "PPUC_EXECUTABLE_VERSION_MAJOR\s+[0-9]+" src/ppuc_version.h | grep -Eo "[0-9]+")
  minor=$(grep -Eo "PPUC_EXECUTABLE_VERSION_MINOR\s+[0-9]+" src/ppuc_version.h | grep -Eo "[0-9]+")
  patch=$(grep -Eo "PPUC_EXECUTABLE_VERSION_PATCH\s+[0-9]+" src/ppuc_version.h | grep -Eo "[0-9]+")
  echo "${major}.${minor}.${patch}"
)
OUTPUT=${2:-"${ROOT}/PPUC-${VERSION}-${APPIMAGE_ARCH}.AppImage"}
case "${OUTPUT}" in
  /*) ;;
  *) OUTPUT="${ROOT}/${OUTPUT}" ;;
esac

mkdir -p "$(dirname "${OUTPUT}")"

WORK="${ROOT}/build/appimage"
APPDIR="${WORK}/AppDir"
rm -rf "${APPDIR}"
mkdir -p "${APPDIR}" "${WORK}/tools"

# The tree, without the VPX plugin: that one is for VPX's plugin folder and
# ships on its own (ppuc-vpx-plugin-*).
tar -C "${STAGE}" --exclude=./vpx-plugins -cf - . | tar -C "${APPDIR}" -xf -
cp platforms/linux/appimage/AppRun "${APPDIR}/AppRun"
chmod +x "${APPDIR}/AppRun"
cp platforms/linux/appimage/ppuc.desktop "${APPDIR}/ppuc.desktop"
cp platforms/linux/appimage/ppuc.png "${APPDIR}/ppuc.png"
ln -sf ppuc.png "${APPDIR}/.DirIcon"
SHA=$(git rev-parse --short HEAD 2>/dev/null || true)
echo "${VERSION}${SHA:+ (${SHA})}" > "${APPDIR}/VERSION"

is_elf() {
  [ -f "$1" ] && [ "$(head -c 4 "$1" | od -An -c | tr -d ' ')" = "177ELF" ]
}
elf_files() {
  find "${APPDIR}" -type f -print0 | while IFS= read -r -d '' file; do
    if is_elf "${file}"; then printf '%s\0' "${file}"; fi
  done
}

# Some staged libraries still carry the build directory in their RUNPATH
# (SDL_image, SDL_mixer, SDL_ttf, espeak-ng). On another machine that path
# does not exist, or worse, holds something else: only $ORIGIN-relative entries
# stay.
if command -v patchelf >/dev/null 2>&1; then
  while IFS= read -r -d '' file; do
    rpath=$(patchelf --print-rpath "${file}" 2>/dev/null) || continue
    case ":${rpath}:" in
      *:/*) ;;
      *) continue ;;
    esac
    kept=$(echo "${rpath}" | tr ':' '\n' | grep -v '^/' | grep -v '^$' | paste -sd: - || true)
    patchelf --set-rpath "${kept:-\$ORIGIN}" "${file}"
    echo "RUNPATH of ${file#"${APPDIR}"/}: ${rpath} -> ${kept:-\$ORIGIN}"
  done < <(elf_files)
else
  echo "WARNING: no patchelf; RUNPATHs naming the build directory stay in the AppImage" >&2
fi

# The libraries the tree needs from outside it, until nothing new turns up.
# ldd resolves through each file's own RUNPATH, so what it finds inside the
# AppDir is already bundled.
declare -A seen=()
changed=1
while [ "${changed}" = "1" ]; do
  changed=0
  while IFS= read -r -d '' file; do
    while read -r name arrow path _; do
      [ "${arrow}" = "=>" ] && [ "${path#/}" != "${path}" ] || continue
      case "${path}" in
        "${APPDIR}"/*) continue ;;
      esac
      [[ "${name}" =~ ${EXCLUDE} ]] && continue
      # In the tree already, found elsewhere through a RUNPATH that still names
      # the build directory: at run time that does not exist and $ORIGIN wins.
      [ -e "${APPDIR}/${name}" ] && continue
      [ -n "${seen[${name}]:-}" ] && continue
      seen[${name}]=1
      if [ "${name}" = "libstdc++.so.6" ]; then
        mkdir -p "${APPDIR}/compat"
        cp -L "${path}" "${APPDIR}/compat/${name}"
        echo "Bundled ${path} into compat/"
      else
        cp -L "${path}" "${APPDIR}/${name}"
        echo "Bundled ${path}"
        changed=1
      fi
    done < <(LD_LIBRARY_PATH="" ldd "${file}" 2>/dev/null || true)
  done < <(elf_files)
done

# What is still unresolved. A plugin's library that ldd does not find through
# the plugin's own RUNPATH is fine when the tree has it: the program that loads
# the plugin has loaded it by then.
missing=()
while IFS= read -r -d '' file; do
  while read -r name arrow path _; do
    [ "${arrow}" = "=>" ] && [ "${path}" = "not" ] || continue
    [ -n "$(find "${APPDIR}" -name "${name}" -print -quit)" ] && continue
    missing+=("${file#"${APPDIR}"/}: ${name}")
  done < <(LD_LIBRARY_PATH="" ldd "${file}" 2>/dev/null || true)
done < <(elf_files)
if [ "${#missing[@]}" -gt 0 ]; then
  echo "Libraries not found for:" >&2
  printf '  %s\n' "${missing[@]}" >&2
  exit 1
fi

# The newest glibc symbol the tree uses: the oldest system it runs on.
GLIBC_MIN=$(elf_files | xargs -0 objdump -T 2>/dev/null \
  | grep -oE 'GLIBC_[0-9]+\.[0-9]+(\.[0-9]+)?' | sort -uV | tail -n 1)
echo "Needs ${GLIBC_MIN:-an unknown glibc} or newer"
echo "${GLIBC_MIN}" > "${WORK}/glibc-min.txt"

fetch() {
  # fetch <url> <file> <sha256>
  if [ ! -f "$2" ] || ! echo "$3  $2" | sha256sum --check --status; then
    curl -fsSL -o "$2" "$1"
    echo "$3  $2" | sha256sum --check
  fi
}
if [ -z "${APPIMAGETOOL:-}" ]; then
  case "$(uname -m)" in
    x86_64) tool_arch=x86_64; tool_sha=${APPIMAGETOOL_SHA256_X86_64} ;;
    aarch64) tool_arch=aarch64; tool_sha=${APPIMAGETOOL_SHA256_AARCH64} ;;
    *) echo "No appimagetool for $(uname -m); set APPIMAGETOOL." >&2; exit 1 ;;
  esac
  APPIMAGETOOL="${WORK}/tools/appimagetool-${tool_arch}.AppImage"
  fetch "https://github.com/AppImage/appimagetool/releases/download/${APPIMAGETOOL_VERSION}/appimagetool-${tool_arch}.AppImage" \
    "${APPIMAGETOOL}" "${tool_sha}"
  chmod +x "${APPIMAGETOOL}"
fi
if [ -z "${APPIMAGE_RUNTIME:-}" ]; then
  case "${APPIMAGE_ARCH}" in
    x86_64) runtime_sha=${APPIMAGE_RUNTIME_SHA256_X86_64} ;;
    aarch64) runtime_sha=${APPIMAGE_RUNTIME_SHA256_AARCH64} ;;
  esac
  APPIMAGE_RUNTIME="${WORK}/tools/runtime-${APPIMAGE_ARCH}"
  fetch "https://github.com/AppImage/type2-runtime/releases/download/${APPIMAGE_RUNTIME_VERSION}/runtime-${APPIMAGE_ARCH}" \
    "${APPIMAGE_RUNTIME}" "${runtime_sha}"
fi

# appimagetool is an AppImage itself; containers and CI runners lack FUSE.
rm -f "${OUTPUT}"
APPIMAGE_EXTRACT_AND_RUN=1 ARCH="${APPIMAGE_ARCH}" "${APPIMAGETOOL}" \
  --no-appstream --runtime-file "${APPIMAGE_RUNTIME}" "${APPDIR}" "${OUTPUT}"
chmod +x "${OUTPUT}"
echo "Wrote ${OUTPUT}"
