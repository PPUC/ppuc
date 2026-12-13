#!/bin/bash
#
# Builds only VPX's PPUC plugin (docs/VPX_PLUGIN.md), for a platform VPX runs
# on that ppuc-pinmame is not built for. The plugin needs Lua, yaml-cpp and
# vpinball's plugin headers, which this stages, and none of the rest of the
# stack (PinMAME, libppuc, SDL, FFmpeg, the media plugins).
#
# Usage: platforms/vpx-plugin.sh <platform> <arch>
#   win x64   MSVC, as VPX's own Windows builds: plugin-ppuc64.dll
#   win x86   MSVC, 32 bit: plugin-ppuc.dll
#
# Stages the plugin as the full builds do, into ppuc/vpx-plugins/ppuc with the
# installer beside it (ppuc_stage_vpx_plugin).
#
# The scoreboard draws with VPX's SDL, SDL_image and SDL_ttf, as on macOS and
# Linux. VPX ships them as DLLs (SDL364.dll, SDL3_image64.dll, SDL3_ttf64.dll on
# x64, SDL3.dll and so on on x86), and the plugin links to those DLLs by name:
# their headers come from the revisions VPX pins, and their import libraries
# are made from the export lists in the same sources (src/*.sym), so SDL itself
# is never built here. At run time Windows finds them in VPX's folder, where VPX
# has already loaded them.

set -e

PLATFORM="$1"
ARCH="$2"

source ./platforms/config.sh

case "${PLATFORM}-${ARCH}" in
   win-x64) GENERATOR_ARCH="x64" ;;
   win-x86) GENERATOR_ARCH="Win32" ;;
   *)
      echo "platforms/vpx-plugin.sh builds win x64 and win x86; ${PLATFORM} ${ARCH} has a full build in platforms/${PLATFORM}/${ARCH}/build.sh" >&2
      exit 1
      ;;
esac

case "${ARCH}" in
   x64) DLL_SUFFIX="64" ; LIB_MACHINE="X64" ;;
   x86) DLL_SUFFIX="" ; LIB_MACHINE="X86" ;;
esac

BUILD_TYPE="${BUILD_TYPE:-Release}"
# CMake's own choice on Windows is the newest Visual Studio it finds; GitHub's
# windows-2025 has Visual Studio 2026 and no 2022. PPUC_CMAKE_GENERATOR picks
# one by name.
GENERATOR_ARGS=()
if [ -n "${PPUC_CMAKE_GENERATOR:-}" ]; then
   GENERATOR_ARGS=(-G "${PPUC_CMAKE_GENERATOR}")
fi
BUILD_LIBS="${PPUC_SOURCE_ROOT}/third-party/build-libs/${PLATFORM}-${ARCH}"
RUNTIME_LIBS="${PPUC_SOURCE_ROOT}/third-party/runtime-libs/${PLATFORM}-${ARCH}"

echo "Building VPX's PPUC plugin for ${PLATFORM} ${ARCH} (${PPUC_CMAKE_GENERATOR:-newest Visual Studio}, ${BUILD_TYPE})"
echo "  LUA_VERSION: ${LUA_VERSION}"
echo "  VPINBALL_SHA: ${VPINBALL_SHA}"

mkdir -p external "${BUILD_LIBS}" "${RUNTIME_LIBS}" third-party/include
cd external

ppuc_stage_lua_source
# vpinball's plugin headers (plugins/plugins), at the revision the full builds
# use. Staged even when the media plugins are switched off.
PPUC_BUILD_VPINBALL_MEDIA_PLUGINS=1 ppuc_stage_vpinball_source

# Visual Studio's lib.exe, which makes an import library from a .def file.
VSWHERE="/c/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe"
LIB_EXE="$("${VSWHERE}" -latest -products '*' -find 'VC/Tools/MSVC/**/bin/Hostx64/x64/lib.exe' | head -1 | tr -d '\r')"
if [ -z "${LIB_EXE}" ]; then
   echo "Cannot find Visual Studio's lib.exe through ${VSWHERE}" >&2
   exit 1
fi
LIB_EXE="$(cygpath -u "${LIB_EXE}")"

# One of VPX's SDL libraries: its headers into third-party/include, and an
# import library for VPX's DLL of it into the build libraries.
#   $1 repository (libsdl-org/<name>)  $2 revision  $3 export list in it
#   $4 header folder in include/       $5 VPX's DLL, without .dll
stage_vpx_sdl_library() {
   local repo="$1" sha="$2" sym="$3" headers="$4" dll="$5"
   if [ "$(cat "${repo}/cache.txt" 2>/dev/null)" != "${sha}" ]; then
      echo "Fetching ${repo} ${sha} (headers and exports only)"
      rm -rf "${repo}"
      mkdir "${repo}"
      (
         cd "${repo}"
         curl -sfL "https://github.com/libsdl-org/${repo}/archive/${sha}.tar.gz" -o source.tar.gz
         # Only what is used: the whole archive has symlinks (Xcode's
         # frameworks) that Git's tar on Windows cannot make.
         tar xzf source.tar.gz "${repo}-${sha}/include" "${repo}-${sha}/${sym}"
         mv "${repo}-${sha}" "${repo}"
         rm source.tar.gz
      )
      echo "${sha}" > "${repo}/cache.txt"
   fi
   rm -rf "../third-party/include/${headers}"
   cp -a "${repo}/${repo}/include/${headers}" ../third-party/include/
   {
      echo "LIBRARY ${dll}.dll"
      echo "EXPORTS"
      sed -n 's/^[[:space:]]*\([A-Za-z_][A-Za-z0-9_]*\);[[:space:]]*$/\1/p' "${repo}/${repo}/${sym}"
   } > "${repo}/${dll}.def"
   # Options with -, not /: Git's bash would take /DEF: for a path.
   "${LIB_EXE}" -NOLOGO -MACHINE:${LIB_MACHINE} \
      -DEF:"$(cygpath -w "${repo}/${dll}.def")" \
      -OUT:"$(cygpath -w "${BUILD_LIBS}/${dll}.lib")"
   echo "  ${dll}.lib: $(($(wc -l < "${repo}/${dll}.def") - 2)) functions of ${repo} ${sha}"
}

# The revisions VPX itself pins, which its DLLs are built from. Read from its
# config.sh directly: ppuc_vpinball_pin lets ppuc's own SDL_image pin stand in
# for VPX's, which suits ppuc's builds of VPX's plugins but not VPX's DLLs.
vpx_pin() {
   sed -n "s/^$1=//p" "$(ppuc_vpinball_root)/platforms/config.sh" | head -1
}
VPX_SDL_SHA="$(vpx_pin SDL_SHA)"
VPX_SDL_IMAGE_SHA="$(vpx_pin SDL_IMAGE_SHA)"
VPX_SDL_TTF_SHA="$(vpx_pin SDL_TTF_SHA)"
if [ -z "${VPX_SDL_SHA}" ] || [ -z "${VPX_SDL_IMAGE_SHA}" ] || [ -z "${VPX_SDL_TTF_SHA}" ]; then
   echo "Cannot read VPX's SDL pins from $(ppuc_vpinball_root)/platforms/config.sh" >&2
   exit 1
fi
stage_vpx_sdl_library SDL "${VPX_SDL_SHA}" src/dynapi/SDL_dynapi.sym SDL3 "SDL3${DLL_SUFFIX}"
stage_vpx_sdl_library SDL_image "${VPX_SDL_IMAGE_SHA}" src/SDL_image.sym SDL3_image "SDL3_image${DLL_SUFFIX}"
stage_vpx_sdl_library SDL_ttf "${VPX_SDL_TTF_SHA}" src/SDL_ttf.sym SDL3_ttf "SDL3_ttf${DLL_SUFFIX}"

# dr_mp3, for the MP3 sounds of ppuc.playSound (a video mode's): one header of
# SDL_mixer's sources, where CMakeLists.txt looks for it.
DR_MP3="SDL3_mixer/SDL_mixer/src/dr_libs/dr_mp3.h"
if [ "$(cat SDL3_mixer/dr_mp3.txt 2>/dev/null)" != "${SDL_MIXER_SHA}" ] || [ ! -f "${DR_MP3}" ]; then
   mkdir -p "$(dirname "${DR_MP3}")"
   curl -sfL "https://raw.githubusercontent.com/libsdl-org/SDL_mixer/${SDL_MIXER_SHA}/src/dr_libs/dr_mp3.h" -o "${DR_MP3}"
   echo "${SDL_MIXER_SHA}" > SDL3_mixer/dr_mp3.txt
fi

# yaml-cpp at the revision libppuc builds (its platforms/config.sh at
# LIBPPUC_SHA). VPX has no yaml-cpp of its own, so the plugin brings it, linked
# in statically: one file to install, and no yaml-cpp DLL to clash with another
# plugin's.
if [ -n "${LIBPPUC_SOURCE_DIR:-}" ]; then
   LIBPPUC_CONFIG="$(cat "${LIBPPUC_SOURCE_DIR}/platforms/config.sh")"
else
   LIBPPUC_CONFIG="$(curl -sfL "https://raw.githubusercontent.com/PPUC/libppuc/${LIBPPUC_SHA}/platforms/config.sh")"
fi
YAML_CPP_SHA="$(printf '%s\n' "${LIBPPUC_CONFIG}" | sed -n 's/^YAML_CPP_SHA=//p' | head -1)"
if [ -z "${YAML_CPP_SHA}" ]; then
   echo "Cannot read YAML_CPP_SHA from libppuc ${LIBPPUC_SHA}" >&2
   exit 1
fi
echo "  YAML_CPP_SHA: ${YAML_CPP_SHA} (libppuc's)"

YAML_CPP_KEY="${YAML_CPP_SHA}-${PLATFORM}-${ARCH}-${BUILD_TYPE}"
if [ "$(cat yaml-cpp/cache.txt 2>/dev/null)" != "${YAML_CPP_KEY}" ] ||
   [ ! -f "${BUILD_LIBS}/yaml-cpp.lib" ]; then
   echo "Building yaml-cpp ${YAML_CPP_SHA}"
   rm -rf yaml-cpp
   mkdir yaml-cpp
   (
      cd yaml-cpp
      prepare_dependency_source yaml-cpp "${YAML_CPP_SHA}" \
         "https://github.com/jbeder/yaml-cpp/archive/${YAML_CPP_SHA}.tar.gz" YAML_CPP_SOURCE_DIR
      cd yaml-cpp
      cmake "${GENERATOR_ARGS[@]}" -A "${GENERATOR_ARCH}" \
         -DYAML_BUILD_SHARED_LIBS=OFF \
         -DYAML_CPP_BUILD_CONTRIB=OFF \
         -DYAML_CPP_BUILD_TOOLS=OFF \
         -DYAML_CPP_BUILD_TESTS=OFF \
         -DYAML_CPP_FORMAT_SOURCE=OFF \
         -DYAML_CPP_INSTALL=OFF \
         -B build
      cmake --build build --config "${BUILD_TYPE}"
   )
   echo "${YAML_CPP_KEY}" > yaml-cpp/cache.txt
fi
rm -rf ../third-party/include/yaml-cpp
cp -a yaml-cpp/yaml-cpp/include/yaml-cpp ../third-party/include/
cp yaml-cpp/yaml-cpp/build/${BUILD_TYPE}/yaml-cpp.lib "${BUILD_LIBS}/"
rm -f "${RUNTIME_LIBS}"/*yaml-cpp*

# Headers the plugin shares with the rest of the stack, fetched as the files
# they are: io-boards' protocol headers at libppuc's IO_BOARDS_SHA (the wire
# protocol's numbers and events), and PinMAME's PinMAMEPlugin.h at PINMAME_SHA
# (the PinMAME plugin's messages, which the plugin answers in PinMAME's place).
fetch_header() { # $1 URL, $2 file
   mkdir -p "$(dirname "$2")"
   curl -sfL "$1" -o "$2.new" || { echo "Cannot fetch $1" >&2; exit 1; }
   mv "$2.new" "$2"
}
IO_BOARDS_SHA="$(printf '%s\n' "${LIBPPUC_CONFIG}" | sed -n 's/^IO_BOARDS_SHA=//p' | head -1)"
if [ -z "${IO_BOARDS_SHA}" ]; then
   echo "Cannot read IO_BOARDS_SHA from libppuc ${LIBPPUC_SHA}" >&2
   exit 1
fi
echo "  IO_BOARDS_SHA: ${IO_BOARDS_SHA} (libppuc's)"
for header in PPUCProtocolV2.h PPUCTimings.h PPUCPlatforms.h PPUCBoardTypes.h EventDispatcher/Event.h; do
   fetch_header "https://raw.githubusercontent.com/PPUC/io-boards/${IO_BOARDS_SHA}/src/${header}" \
      "../third-party/include/io-boards/$(basename "${header}")"
done
echo "  PINMAME_SHA: ${PINMAME_SHA}"
fetch_header "https://raw.githubusercontent.com/mkalkbrenner/pinmame/${PINMAME_SHA}/src/libpinmame/PinMAMEPlugin.h" \
   ../third-party/include/pinmame/PinMAMEPlugin.h

cd ..

cmake "${GENERATOR_ARGS[@]}" -A "${GENERATOR_ARCH}" \
   -DPLATFORM="${PLATFORM}" -DARCH="${ARCH}" \
   -DPPUC_ONLY_VPX_PLUGIN=ON \
   -DPPUC_BUILD_MENU=OFF -DPPUC_BUILD_BACKBOX=OFF -DPPUC_BUILD_TESTS=OFF \
   -B build
cmake --build build --config "${BUILD_TYPE}" --target PpucVpxPlugin

ppuc_stage_vpx_plugin
ls -l ppuc/vpx-plugins ppuc/vpx-plugins/ppuc
