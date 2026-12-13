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

BUILD_TYPE="${BUILD_TYPE:-Release}"
GENERATOR="${PPUC_CMAKE_GENERATOR:-Visual Studio 17 2022}"
BUILD_LIBS="${PPUC_SOURCE_ROOT}/third-party/build-libs/${PLATFORM}-${ARCH}"
RUNTIME_LIBS="${PPUC_SOURCE_ROOT}/third-party/runtime-libs/${PLATFORM}-${ARCH}"

echo "Building VPX's PPUC plugin for ${PLATFORM} ${ARCH} (${GENERATOR}, ${BUILD_TYPE})"
echo "  LUA_VERSION: ${LUA_VERSION}"
echo "  VPINBALL_SHA: ${VPINBALL_SHA}"

mkdir -p external "${BUILD_LIBS}" "${RUNTIME_LIBS}" third-party/include
cd external

ppuc_stage_lua_source
# vpinball's plugin headers (plugins/plugins), at the revision the full builds
# use. Staged even when the media plugins are switched off.
PPUC_BUILD_VPINBALL_MEDIA_PLUGINS=1 ppuc_stage_vpinball_source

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
      cmake -G "${GENERATOR}" -A "${GENERATOR_ARCH}" \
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

cd ..

cmake -G "${GENERATOR}" -A "${GENERATOR_ARCH}" \
   -DPLATFORM="${PLATFORM}" -DARCH="${ARCH}" \
   -DPPUC_ONLY_VPX_PLUGIN=ON \
   -DPPUC_BUILD_MENU=OFF -DPPUC_BUILD_BACKBOX=OFF -DPPUC_BUILD_TESTS=OFF \
   -B build
cmake --build build --config "${BUILD_TYPE}" --target PpucVpxPlugin

ppuc_stage_vpx_plugin
ls -l ppuc/vpx-plugins ppuc/vpx-plugins/ppuc
