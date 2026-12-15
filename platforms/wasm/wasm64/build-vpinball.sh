#!/bin/bash
#
# Builds VPX's web version (WebAssembly) with PPUC's plugin linked in.
#
# VPX's web build loads no plugins at run time: each is a static library linked
# into VPX's executable and registered by name in its src/core/player.cpp. So
# PPUC's plugin cannot be dropped into a VPX someone else built; it reaches the
# web only in a VPX built with it, which this script does:
#
#   1. platforms/vpx-plugin.sh wasm wasm64 builds the plugin
#      (ppuc/vpx-plugins/ppuc-wasm), unless it is there already.
#   2. VPX at VPINBALL_SHA is unpacked into external/wasm-wasm64/vpinball, a
#      tree of its own: VPX's web dependencies stage into its third-party/,
#      which must not mix with the tree the other builds use.
#   3. vpinball-ppuc.patch adds VPX_EXTRA_STATIC_PLUGINS, a configure-time
#      list of plugins from outside VPX's tree, until VPX has it.
#      (Proposed upstream; once merged and pinned, the patch goes.)
#   4. VPX's platforms/wasm-wasm64/external.sh builds its web dependencies
#      (SDL, FFmpeg, PinMAME, ...); the first run takes long, later runs are
#      cached by VPX's own revision checks.
#   5. VPX is configured with vpinball-ppuc.cmake, an initial cache script
#      that lists PPUC, plugin-ppuc.a, libyaml-cpp.a and the Lua game kit's
#      preload in those variables, and built.
#
# The result is VPX's web folder in external/wasm-wasm64/vpinball/build/
# wasm-wasm64 (vpinball.html, .js, .wasm, .data and the rest), served by any
# web server that sends the headers VPX's web build needs for threads; VPX's
# apps/web/sw.js adds them when the page is served from plain files.
#
# Needs Emscripten EMSCRIPTEN_VERSION (platforms/config.sh): source emsdk_env.sh
# first. VPINBALL_SOURCE_DIR builds a local VPX checkout instead of the pin; it
# is copied, never patched in place.

set -e

cd "$(dirname "$0")/../../.."

source ./platforms/config.sh

if [ -z "${EMSDK:-}" ] || ! command -v emcc > /dev/null; then
   echo "EMSDK is not set: install emsdk ${EMSCRIPTEN_VERSION} and source emsdk_env.sh first" >&2
   exit 1
fi

# VPX's libwinevbs needs bison 3.8 or newer; macOS has 2.3 and Homebrew
# installs its bison beside, not over, it.
if [ "$(uname -s)" = "Darwin" ] && command -v brew > /dev/null; then
   BISON_PREFIX="$(brew --prefix bison 2>/dev/null || true)"
   if [ -x "${BISON_PREFIX}/bin/bison" ]; then
      export PATH="${BISON_PREFIX}/bin:${PATH}"
   fi
fi

BUILD_TYPE="${BUILD_TYPE:-Release}"
NUM_PROCS="$(sysctl -n hw.ncpu 2>/dev/null || nproc 2>/dev/null || echo 4)"
PLUGIN_DIR="${PPUC_SOURCE_ROOT}/ppuc/vpx-plugins/ppuc-wasm"
VPX_CACHE_DIR="${PPUC_SOURCE_ROOT}/external/wasm-wasm64"
VPX_DIR="${VPX_CACHE_DIR}/vpinball"

echo "Building VPX's web version with PPUC's plugin (${BUILD_TYPE})"
echo "  VPINBALL_SHA: ${VPINBALL_SHA}"
echo "  emcc: $(emcc -dumpversion)"

if [ ! -f "${PLUGIN_DIR}/plugin-ppuc.a" ] || [ "${PPUC_REBUILD_PLUGIN:-0}" = "1" ]; then
   BUILD_TYPE="${BUILD_TYPE}" platforms/vpx-plugin.sh wasm wasm64
fi
# The plugin folder carries them for VPX builds of others; a plugin built
# before they changed would carry old ones.
cp platforms/wasm/wasm64/vpinball-ppuc.cmake platforms/wasm/wasm64/vpinball-ppuc.patch "${PLUGIN_DIR}/"

# VPX's sources, patched. The key includes the patch, so a changed patch
# unpacks a fresh tree.
expected="$(dependency_cache_key "${VPINBALL_SHA}" VPINBALL_SOURCE_DIR)-$(cksum < platforms/wasm/wasm64/vpinball-ppuc.patch | cut -d' ' -f1)"
found="$(cat "${VPX_CACHE_DIR}/cache.txt" 2>/dev/null || echo "")"
if [ "${expected}" != "${found}" ] || [ ! -f "${VPX_DIR}/CMakeLists.txt" ]; then
   echo "Preparing vpinball for the web. Expected: ${expected}, Found: ${found}"
   # Keeps VPX's built web dependencies (its external/), the long part.
   if [ -d "${VPX_DIR}/external" ]; then
      mv "${VPX_DIR}/external" "${VPX_CACHE_DIR}/external.keep"
   fi
   rm -rf "${VPX_DIR}"
   mkdir -p "${VPX_CACHE_DIR}"
   source_dir="$(dependency_source_dir VPINBALL_SOURCE_DIR)"
   if [ -n "${source_dir}" ]; then
      echo "Copying VPINBALL_SOURCE_DIR: ${source_dir}"
      mkdir -p "${VPX_DIR}"
      # Not what a build of that checkout made, but its folders per platform:
      # VPX's external.sh copies its libraries into them.
      rsync -a --exclude .git --exclude /external --exclude /build \
         --exclude '/third-party/build-libs/*/**' --exclude '/third-party/runtime-libs/*/**' \
         "${source_dir}/" "${VPX_DIR}/"
   else
      (
         cd "${VPX_CACHE_DIR}"
         curl -sfL "https://github.com/PPUC/vpinball/archive/${VPINBALL_SHA}.tar.gz" -o vpinball.tar.gz
         tar xzf vpinball.tar.gz
         rm vpinball.tar.gz
         mv "vpinball-${VPINBALL_SHA}" vpinball
      )
   fi
   if [ -d "${VPX_CACHE_DIR}/external.keep" ]; then
      mv "${VPX_CACHE_DIR}/external.keep" "${VPX_DIR}/external"
   fi
   patch -d "${VPX_DIR}" -p1 --binary < platforms/wasm/wasm64/vpinball-ppuc.patch
   echo "${expected}" > "${VPX_CACHE_DIR}/cache.txt"
fi

(
   cd "${VPX_DIR}"
   BUILD_TYPE="${BUILD_TYPE}" ./platforms/wasm-wasm64/external.sh
   emcmake cmake \
      -DPLATFORM=wasm \
      -DARCH=wasm64 \
      -DCMAKE_BUILD_TYPE="${BUILD_TYPE}" \
      -C "${PLUGIN_DIR}/vpinball-ppuc.cmake" \
      -B build/wasm-wasm64
   cmake --build build/wasm-wasm64 -- -j"${NUM_PROCS}"
)

ls -l "${VPX_DIR}/build/wasm-wasm64/"vpinball.*
