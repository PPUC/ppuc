#!/bin/bash

set -e

source ./platforms/config.sh

NUM_PROCS=$(nproc)

echo "Building libraries..."
echo "  SDL_IMAGE_SHA: ${SDL_IMAGE_SHA}"
echo "  SDL_MIXER_SHA: ${SDL_MIXER_SHA}"
echo "  FLITE_SHA: ${FLITE_SHA}"
echo "  ESPEAK_NG_SHA: ${ESPEAK_NG_SHA}"
echo "  LUA_VERSION: ${LUA_VERSION}"
echo "  PINMAME_SHA: ${PINMAME_SHA}"
echo "  PINMAME_NVRAM_MAPS_SHA: ${PINMAME_NVRAM_MAPS_SHA}"
echo "  LIBPPUC_SHA: ${LIBPPUC_SHA}"
print_dependency_source LIBPPUC "${LIBPPUC_SHA}" LIBPPUC_SOURCE_DIR
echo "  LIBSDLDMD_SHA: ${LIBSDLDMD_SHA}"
print_dependency_source LIBSDLDMD "${LIBSDLDMD_SHA}" LIBSDLDMD_SOURCE_DIR
echo "  LIBVPXHOST_SHA: ${LIBVPXHOST_SHA}"
print_dependency_source LIBVPXHOST "${LIBVPXHOST_SHA}" LIBVPXHOST_SOURCE_DIR
echo "  VPINBALL_SHA: ${VPINBALL_SHA}"
print_dependency_source VPINBALL "${VPINBALL_SHA}" VPINBALL_SOURCE_DIR
echo ""

if [ -z "${CACHE_DIR}" ]; then
   CACHE_DIR="external/cache/${BUILD_TYPE}"
fi

echo "Build type: ${BUILD_TYPE}"
echo "Cache dir: ${CACHE_DIR}"
echo "Procs: ${NUM_PROCS}"
echo ""

mkdir -p external ${CACHE_DIR}
cd external

ppuc_stage_lua_source
ppuc_stage_miniz_source
ppuc_stage_libvpxhost_source

#
# build libsdldmd, SDL3_image, SDL3_mixer
#

# Staged before libsdldmd is built, because libsdldmd is built with it:
# ppuc_sdl_sha reads the SDL revision out of vpinball, which has to be on
# disk by then. It is in the cache key too, so moving vpinball's SDL
# rebuilds libsdldmd rather than leaving one built against the old one.
PPUC_SDL_SHA="$(ppuc_sdl_sha)"
LIBSDLDMD_EXPECTED_SHA="$(dependency_cache_key "${LIBSDLDMD_SHA}" LIBSDLDMD_SOURCE_DIR)-sdl${PPUC_SDL_SHA}"
LIBSDLDMD_FOUND_SHA="$([ -f libsdldmd/cache.txt ] && cat libsdldmd/cache.txt || echo "")"

if [ -n "${LIBSDLDMD_SHA}" ] && [ "${LIBSDLDMD_EXPECTED_SHA}" != "${LIBSDLDMD_FOUND_SHA}" ]; then
   echo "Building libsdldmd. Expected: ${LIBSDLDMD_EXPECTED_SHA}, Found: ${LIBSDLDMD_FOUND_SHA}"

   rm -rf libsdldmd
   mkdir libsdldmd
   cd libsdldmd

   prepare_dependency_source libsdldmd "${LIBSDLDMD_SHA}" "https://github.com/PPUC/libsdldmd/archive/${LIBSDLDMD_SHA}.tar.gz" LIBSDLDMD_SOURCE_DIR
   cd libsdldmd

   SDL_SHA=${PPUC_SDL_SHA} BUILD_TYPE=${BUILD_TYPE} platforms/linux/aarch64/external.sh
   cmake \
      -DPLATFORM=linux \
      -DARCH=aarch64 \
      -DBUILD_STATIC=OFF \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cd ..

   echo "$LIBSDLDMD_EXPECTED_SHA" > cache.txt

   cd ..
fi

SDL3_IMAGE_EXPECTED_SHA="${SDL_IMAGE_SHA}-${LIBSDLDMD_SHA}"
SDL3_IMAGE_FOUND_SHA="$([ -f SDL3_image/cache.txt ] && cat SDL3_image/cache.txt || echo "")"

if [ "${SDL3_IMAGE_EXPECTED_SHA}" != "${SDL3_IMAGE_FOUND_SHA}" ]; then
   echo "Building SDL3_image. Expected: ${SDL3_IMAGE_EXPECTED_SHA}, Found: ${SDL3_IMAGE_FOUND_SHA}"

   rm -rf SDL3_image
   mkdir SDL3_image
   cd SDL3_image

   curl -sL https://github.com/libsdl-org/SDL_image/archive/${SDL_IMAGE_SHA}.tar.gz -o SDL_image-${SDL_IMAGE_SHA}.tar.gz
   tar xzf SDL_image-${SDL_IMAGE_SHA}.tar.gz
   mv SDL_image-${SDL_IMAGE_SHA} SDL_image
   cd SDL_image
   ./external/download.sh
   cmake \
      -DBUILD_SHARED_LIBS=ON \
      -DSDLIMAGE_SAMPLES=OFF \
      -DSDLIMAGE_DEPS_SHARED=ON \
      -DSDLIMAGE_VENDORED=ON \
      -DSDLIMAGE_AVIF=OFF \
      -DSDLIMAGE_WEBP=OFF \
      -DSDL3_DIR=../../libsdldmd/libsdldmd/external/SDL/build \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cd ..

   echo "$SDL3_IMAGE_EXPECTED_SHA" > cache.txt

   cd ..
fi

SDL3_MIXER_EXPECTED_SHA="${SDL_MIXER_SHA}-${LIBSDLDMD_SHA}-mp3only-v2"
SDL3_MIXER_FOUND_SHA="$([ -f SDL3_mixer/cache.txt ] && cat SDL3_mixer/cache.txt || echo "")"

if [ "${SDL3_MIXER_EXPECTED_SHA}" != "${SDL3_MIXER_FOUND_SHA}" ]; then
   echo "Building SDL3_mixer. Expected: ${SDL3_MIXER_EXPECTED_SHA}, Found: ${SDL3_MIXER_FOUND_SHA}"

   rm -rf SDL3_mixer
   mkdir SDL3_mixer
   cd SDL3_mixer

   curl -sL https://github.com/libsdl-org/SDL_mixer/archive/${SDL_MIXER_SHA}.tar.gz -o SDL_mixer-${SDL_MIXER_SHA}.tar.gz
   tar xzf SDL_mixer-${SDL_MIXER_SHA}.tar.gz
   mv SDL_mixer-${SDL_MIXER_SHA#release-} SDL_mixer 2>/dev/null || mv SDL_mixer-${SDL_MIXER_SHA} SDL_mixer
   cd SDL_mixer
   cmake \
      -DBUILD_SHARED_LIBS=ON \
      -DSDLMIXER_SAMPLES=OFF \
      -DSDLMIXER_FLAC=OFF \
      -DSDLMIXER_GME=OFF \
      -DSDLMIXER_MOD=OFF \
      -DSDLMIXER_MP3=ON \
      -DSDLMIXER_MP3_DRMP3=ON \
      -DSDLMIXER_MP3_MPG123=OFF \
      -DSDLMIXER_OPUS=OFF \
      -DSDLMIXER_VORBIS_STB=OFF \
      -DSDLMIXER_VORBIS_VORBISFILE=OFF \
      -DSDLMIXER_VORBIS_TREMOR=OFF \
      -DSDLMIXER_WAVPACK=OFF \
      -DSDLMIXER_MIDI=OFF \
      -DSDL3_DIR=../../libsdldmd/libsdldmd/external/SDL/build \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cd ..

   echo "$SDL3_MIXER_EXPECTED_SHA" > cache.txt

   cd ..
fi

#
# espeak-ng
#

ESPEAK_NG_EXPECTED_SHA="${ESPEAK_NG_SHA}"
ESPEAK_NG_FOUND_SHA="$([ -f espeak-ng/cache.txt ] && cat espeak-ng/cache.txt || echo "")"
ESPEAK_NG_INSTALL_DIR="espeak-ng/espeak-ng/install"
ESPEAK_NG_ARTIFACTS_OK=0
if [ -d "${ESPEAK_NG_INSTALL_DIR}/include/espeak-ng" ] && \
   ls "${ESPEAK_NG_INSTALL_DIR}"/lib/libespeak-ng*.so* >/dev/null 2>&1 && \
   [ -d "${ESPEAK_NG_INSTALL_DIR}/share/espeak-ng-data" ]; then
   ESPEAK_NG_ARTIFACTS_OK=1
fi

if [ "${ESPEAK_NG_EXPECTED_SHA}" != "${ESPEAK_NG_FOUND_SHA}" ] || [ "${ESPEAK_NG_ARTIFACTS_OK}" -ne 1 ]; then
   echo "Building espeak-ng. Expected: ${ESPEAK_NG_EXPECTED_SHA}, Found: ${ESPEAK_NG_FOUND_SHA}"

   rm -rf espeak-ng
   mkdir espeak-ng
   cd espeak-ng

   curl -sL https://github.com/espeak-ng/espeak-ng/archive/refs/tags/${ESPEAK_NG_SHA}.tar.gz -o espeak-ng-${ESPEAK_NG_SHA}.tar.gz
   tar xzf espeak-ng-${ESPEAK_NG_SHA}.tar.gz
   mv espeak-ng-${ESPEAK_NG_SHA} espeak-ng
   cd espeak-ng
   cmake \
      -DBUILD_SHARED_LIBS=ON \
      -DBUILD_TESTING=OFF \
      -DUSE_MBROLA=OFF \
      -DUSE_LIBSONIC=OFF \
      -DUSE_LIBPCAUDIO=OFF \
      -DUSE_SPEECHPLAYER=OFF \
      -DUSE_ASYNC=OFF \
      -DCMAKE_INSTALL_PREFIX="$(pwd)/install" \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cmake --install build
   cd ..

   echo "$ESPEAK_NG_EXPECTED_SHA" > cache.txt

   cd ..
fi

#
# flite
#

FLITE_EXPECTED_SHA="${FLITE_SHA}"
FLITE_FOUND_SHA="$([ -f flite/cache.txt ] && cat flite/cache.txt || echo "")"
FLITE_INSTALL_DIR="flite/flite/install"
FLITE_ARTIFACTS_OK=0
if [ -f "${FLITE_INSTALL_DIR}/include/flite.h" ] && ls "${FLITE_INSTALL_DIR}"/lib/libflite*.a >/dev/null 2>&1; then
   FLITE_ARTIFACTS_OK=1
fi

if [ "${FLITE_EXPECTED_SHA}" != "${FLITE_FOUND_SHA}" ] || [ "${FLITE_ARTIFACTS_OK}" -ne 1 ]; then
   echo "Building flite. Expected: ${FLITE_EXPECTED_SHA}, Found: ${FLITE_FOUND_SHA}"

   rm -rf flite
   mkdir flite
   cd flite

   curl -sL https://github.com/festvox/flite/archive/${FLITE_SHA}.tar.gz -o flite-${FLITE_SHA}.tar.gz
   tar xzf flite-${FLITE_SHA}.tar.gz
   mv flite-${FLITE_SHA} flite
   cd flite
   ./configure \
      --prefix="$(pwd)/install" \
      CFLAGS="-fPIC -O2"
   # The full upstream "make" also enters Flite's CLI/tool targets. On a clean
   # Linux build that can fail in main/ because flite_voice_list.c is treated as
   # an unconditional all-target prerequisite without a standalone build rule.
   # We only need headers and static libraries for ppuc, so build the library
   # directories directly and stage them ourselves.
   make -j${NUM_PROCS} -C src
   make -j${NUM_PROCS} -C lang
   mkdir -p install/include install/lib
   cp -a include/* install/include/
   find build -path '*/lib/libflite*.a' -exec cp {} install/lib/ \;
   cd ..

   echo "$FLITE_EXPECTED_SHA" > cache.txt

   cd ..
fi

#
# pinamame
#

PINMAME_EXPECTED_SHA="${PINMAME_SHA}"
PINMAME_FOUND_SHA="$([ -f pinmame/cache.txt ] && cat pinmame/cache.txt || echo "")"

if [ "${PINMAME_EXPECTED_SHA}" != "${PINMAME_FOUND_SHA}" ]; then
   echo "Building libpinmame. Expected: ${PINMAME_EXPECTED_SHA}, Found: ${PINMAME_FOUND_SHA}"

   rm -rf pinmame
   mkdir pinmame
   cd pinmame

   curl -sL https://github.com/mkalkbrenner/pinmame/archive/${PINMAME_SHA}.tar.gz -o pinmame-${PINMAME_SHA}.tar.gz
   tar xzf pinmame-${PINMAME_SHA}.tar.gz
   mv pinmame-${PINMAME_SHA} pinmame
   cd pinmame
   cp -a cmake/libpinmame/CMakeLists.txt .
   ppuc_stage_plugin_api_headers_into_pinmame
   cmake \
      -DPLATFORM=linux \
      -DARCH=aarch64 \
      -DBUILD_STATIC=OFF \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cd ..

   echo "$PINMAME_EXPECTED_SHA" > cache.txt

   cd ..
fi

PINMAME_NVRAM_MAPS_EXPECTED_SHA="${PINMAME_NVRAM_MAPS_SHA}"
PINMAME_NVRAM_MAPS_FOUND_SHA="$([ -f pinmame-nvram-maps/cache.txt ] && cat pinmame-nvram-maps/cache.txt || echo "")"

if [ "${PINMAME_NVRAM_MAPS_EXPECTED_SHA}" != "${PINMAME_NVRAM_MAPS_FOUND_SHA}" ]; then
   echo "Staging pinmame-nvram-maps. Expected: ${PINMAME_NVRAM_MAPS_EXPECTED_SHA}, Found: ${PINMAME_NVRAM_MAPS_FOUND_SHA}"

   rm -rf pinmame-nvram-maps
   mkdir pinmame-nvram-maps
   cd pinmame-nvram-maps

   # tomlogic renamed this repository to pinball-memory-maps. The old URL still
   # redirects, so the download succeeds, but the archive's top level directory
   # carries the new name -- which is why moving a hard-coded one failed. Take
   # whatever the archive unpacked instead of assuming, so the next rename is a
   # non-event.
   curl -sL https://github.com/tomlogic/pinball-memory-maps/archive/${PINMAME_NVRAM_MAPS_SHA}.tar.gz -o maps.tar.gz
   tar xzf maps.tar.gz
   extracted="$(find . -maxdepth 1 -mindepth 1 -type d | head -1)"
   if [ -z "${extracted}" ]; then
      echo "pinmame-nvram-maps archive did not unpack a directory; is ${PINMAME_NVRAM_MAPS_SHA} valid?" >&2
      exit 1
   fi
   mv "${extracted}" pinmame-nvram-maps

   echo "$PINMAME_NVRAM_MAPS_EXPECTED_SHA" > cache.txt

   cd ..
fi

#
# libppuc
#

LIBPPUC_EXPECTED_SHA="$(dependency_cache_key "${LIBPPUC_SHA}" LIBPPUC_SOURCE_DIR)"
LIBPPUC_FOUND_SHA="$([ -f libppuc/cache.txt ] && cat libppuc/cache.txt || echo "")"

if [ "${LIBPPUC_EXPECTED_SHA}" != "${LIBPPUC_FOUND_SHA}" ]; then
   echo "Building libppuc. Expected: ${LIBPPUC_EXPECTED_SHA}, Found: ${LIBPPUC_FOUND_SHA}"

   rm -rf libppuc
   mkdir libppuc
   cd libppuc

   prepare_dependency_source libppuc "${LIBPPUC_SHA}" "https://github.com/PPUC/libppuc/archive/${LIBPPUC_SHA}.tar.gz" LIBPPUC_SOURCE_DIR
   cd libppuc

   BUILD_TYPE=${BUILD_TYPE} platforms/linux/aarch64/external.sh
   cmake \
      -DPLATFORM=linux \
      -DARCH=aarch64 \
      -DBUILD_STATIC=OFF \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cd ..

   echo "$LIBPPUC_EXPECTED_SHA" > cache.txt

   cd ..
fi

ppuc_clean_runtime_lib_dir "../third-party/runtime-libs/linux-aarch64" linux

cp -a libsdldmd/libsdldmd/third-party/runtime-libs/linux/aarch64/libSDL3.{so,so.*} ../third-party/runtime-libs/linux-aarch64/
cp -a libsdldmd/libsdldmd/third-party/include/SDL3 ../third-party/include/

cp -a SDL3_image/SDL_image/build/libSDL3_image.{so,so.*} ../third-party/runtime-libs/linux-aarch64/
cp -a SDL3_image/SDL_image/include/SDL3_image ../third-party/include/

cp -a SDL3_mixer/SDL_mixer/build/libSDL3_mixer.{so,so.*} ../third-party/runtime-libs/linux-aarch64/
cp -a SDL3_mixer/SDL_mixer/include/SDL3_mixer ../third-party/include/

cp -a espeak-ng/espeak-ng/install/include/espeak-ng ../third-party/include/
cp -a espeak-ng/espeak-ng/install/lib/libespeak-ng*.so* ../third-party/runtime-libs/linux-aarch64/
cp -R espeak-ng/espeak-ng/install/share/espeak-ng-data ../third-party/runtime-libs/linux-aarch64/

mkdir -p ../third-party/include/flite
cp -a flite/flite/install/include/* ../third-party/include/flite/
cp -a flite/flite/install/lib/libflite*.a ../third-party/build-libs/linux-aarch64/

cp -a pinmame/pinmame/build/libpinmame.{so,so.*} ../third-party/runtime-libs/linux-aarch64/
# Under pinmame/, beside PinMAMEPlugin.h: libpinmame's own install puts both
# there, and a sysroot such as Buildroot's only has that layout. The flat copy
# older scripts left behind is removed so it cannot hide a flat include.
rm -f ../third-party/include/libpinmame.h
mkdir -p ../third-party/include/pinmame
cp -a pinmame/pinmame/src/libpinmame/libpinmame.h ../third-party/include/pinmame/
# ppuc-pinmame includes pinmame/PinMAMEPlugin.h itself (the NVRAM save
# message of PINMAME_SHA), not only VPX's media plugins: staged here, so it is
# PinMAME's and not vpinball's older copy in plugins/pinmame, with or without
# the media plugins.
cp -a pinmame/pinmame/src/libpinmame/PinMAMEPlugin.h ../third-party/include/pinmame/
rm -rf ../third-party/pinmame-nvram-maps
mkdir -p ../third-party/pinmame-nvram-maps
cp -a pinmame-nvram-maps/pinmame-nvram-maps/index.json ../third-party/pinmame-nvram-maps/
cp -R pinmame-nvram-maps/pinmame-nvram-maps/maps ../third-party/pinmame-nvram-maps/
cp -R pinmame-nvram-maps/pinmame-nvram-maps/platforms ../third-party/pinmame-nvram-maps/
#cp pinmame/pinmame/src/libpinmame/pinmamedef.h ../third-party/include/

if [ -n "${LIBSDLDMD_SHA}" ]; then
   LIBSDLDMD_DMDUTIL_THIRD_PARTY="libsdldmd/libsdldmd/external/libdmdutil/third-party"

   cp -a libsdldmd/libsdldmd/third-party/runtime-libs/linux/aarch64/libdmdutil.{so,so.*} ../third-party/runtime-libs/linux-aarch64/
   cp -a libsdldmd/libsdldmd/third-party/include/DMDUtil ../third-party/include/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/runtime-libs/linux/aarch64/libusb-1.0.{so,so.*} ../third-party/runtime-libs/linux-aarch64/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/runtime-libs/linux/aarch64/libvni.{so,so.*} ../third-party/runtime-libs/linux-aarch64/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/runtime-libs/linux/aarch64/libzedmd.{so,so.*} ../third-party/runtime-libs/linux-aarch64/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/include/ZeDMD.h ../third-party/include/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/runtime-libs/linux/aarch64/libserum.{so,so.*} ../third-party/runtime-libs/linux-aarch64/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/include/serum.h ../third-party/include/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/include/serum-decode.h ../third-party/include/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/include/vni.h ../third-party/include/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/runtime-libs/linux/aarch64/libserialport.{so,so.*} ../third-party/runtime-libs/linux-aarch64/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/runtime-libs/linux/aarch64/libpupdmd.{so,so.*} ../third-party/runtime-libs/linux-aarch64/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/include/pupdmd.h ../third-party/include/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/runtime-libs/linux/aarch64/libsockpp.{so,so.*} ../third-party/runtime-libs/linux-aarch64/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/runtime-libs/linux/aarch64/libcargs.so ../third-party/runtime-libs/linux-aarch64/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/include/sockpp ../third-party/include/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/include/cargs.h ../third-party/include/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/include/FrameUtil.h ../third-party/include/
   cp -a libsdldmd/libsdldmd/include/SDLDMD ../third-party/include/
   cp -a libsdldmd/libsdldmd/build/libsdldmd.{so,so.*} ../third-party/runtime-libs/linux-aarch64/
fi

cp -a libppuc/libppuc/src/PPUC.h ../third-party/include/
cp -a libppuc/libppuc/src/PPUC_structs.h ../third-party/include/
cp -a libppuc/libppuc/third-party/include/yaml-cpp ../third-party/include/
cp -a libppuc/libppuc/third-party/include/io-boards ../third-party/include/
ppuc_stage_doctest
cp -a libppuc/libppuc/build/libppuc.{so,so.*} ../third-party/runtime-libs/linux-aarch64/
cp -a libppuc/libppuc/third-party/runtime-libs/linux/aarch64/libyaml-cpp.so* ../third-party/runtime-libs/linux-aarch64/

ppuc_prepare_vpinball_media_plugins linux aarch64
