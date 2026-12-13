#!/bin/bash

set -e

source ./platforms/config.sh

NUM_PROCS=$(nproc)

echo "Building libraries..."
echo "  SDL_IMAGE_SHA: ${SDL_IMAGE_SHA}"
echo "  SDL_MIXER_SHA: ${SDL_MIXER_SHA}"
echo "  LUA_VERSION: ${LUA_VERSION}"
echo "  PINMAME_SHA: ${PINMAME_SHA}"
echo "  PINMAME_NVRAM_MAPS_SHA: ${PINMAME_NVRAM_MAPS_SHA}"
echo "  LIBPPUC_SHA: ${LIBPPUC_SHA}"
print_dependency_source LIBPPUC "${LIBPPUC_SHA}" LIBPPUC_SOURCE_DIR
echo "  LIBSDLDMD_SHA: ${LIBSDLDMD_SHA}"
print_dependency_source LIBSDLDMD "${LIBSDLDMD_SHA}" LIBSDLDMD_SOURCE_DIR
echo "  LIBVPXHOST_SHA: ${LIBVPXHOST_SHA}"
print_dependency_source LIBVPXHOST "${LIBVPXHOST_SHA}" LIBVPXHOST_SOURCE_DIR
echo ""

if [ -z "${CACHE_DIR}" ]; then
   CACHE_DIR="external/cache/${BUILD_TYPE}"
fi

echo "Build type: ${BUILD_TYPE}"
echo "Cache dir: ${CACHE_DIR}"
echo "Procs: ${NUM_PROCS}"
echo ""

mkdir -p \
   external \
   ${CACHE_DIR} \
   third-party/include \
   third-party/build-libs/win-mingw-x64 \
   third-party/runtime-libs/win-mingw-x64
cd external

ppuc_stage_lua_source
ppuc_stage_miniz_source
ppuc_stage_libvpxhost_source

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

   SDL_SHA=${PPUC_SDL_SHA} BUILD_TYPE=${BUILD_TYPE} platforms/win-mingw/x64/external.sh
   cmake \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -DPLATFORM=win-mingw \
      -DARCH=x64 \
      -DBUILD_SHARED=ON \
      -DBUILD_STATIC=OFF \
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
   tar xzf SDL_image-${SDL_IMAGE_SHA}.tar.gz --exclude='*/Xcode/*'
   mv SDL_image-${SDL_IMAGE_SHA} SDL_image
   cd SDL_image
   ./external/download.sh
   sed -i.bak 's/OUTPUT_NAME "SDL3_image"/OUTPUT_NAME "SDL3_image64"/g' CMakeLists.txt
   cmake \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -DBUILD_SHARED_LIBS=ON \
      -DSDLIMAGE_SAMPLES=OFF \
      -DSDLIMAGE_DEPS_SHARED=ON \
      -DSDLIMAGE_VENDORED=ON \
      -DSDLIMAGE_AVIF=OFF \
      -DSDLIMAGE_WEBP=OFF \
      -DSDL3_DIR=../../libsdldmd/libsdldmd/external/SDL/build \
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
   tar xzf SDL_mixer-${SDL_MIXER_SHA}.tar.gz --exclude='*/Xcode/*'
   mv SDL_mixer-${SDL_MIXER_SHA#release-} SDL_mixer 2>/dev/null || mv SDL_mixer-${SDL_MIXER_SHA} SDL_mixer
   cd SDL_mixer
   sed -i.bak 's/OUTPUT_NAME "SDL3_mixer"/OUTPUT_NAME "SDL3_mixer64"/g' CMakeLists.txt
   cmake \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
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
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cd ..

   echo "$SDL3_MIXER_EXPECTED_SHA" > cache.txt

   cd ..
fi

PINMAME_EXPECTED_SHA="${PINMAME_SHA}"
PINMAME_FOUND_SHA="$([ -f pinmame/cache.txt ] && cat pinmame/cache.txt || echo "")"

if [ "${PINMAME_EXPECTED_SHA}" != "${PINMAME_FOUND_SHA}" ]; then
   echo "Building libpinmame. Expected: ${PINMAME_EXPECTED_SHA}, Found: ${PINMAME_FOUND_SHA}"

   rm -rf pinmame
   mkdir pinmame
   cd pinmame

   curl -sL https://github.com/vbousquet/pinmame/archive/${PINMAME_SHA}.tar.gz -o pinmame-${PINMAME_SHA}.tar.gz
   tar xzf pinmame-${PINMAME_SHA}.tar.gz
   mv pinmame-${PINMAME_SHA} pinmame
   cd pinmame
   cp -a CMakeLists.txt CMakeLists.txt.orig 2>/dev/null || true
   cp -a cmake/libpinmame/CMakeLists.txt .
   ppuc_stage_plugin_api_headers_into_pinmame
   cmake \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -DPLATFORM=win-mingw \
      -DARCH=x64 \
      -DBUILD_SHARED=ON \
      -DBUILD_STATIC=OFF \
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

LIBPPUC_EXPECTED_SHA="$(dependency_cache_key "${LIBPPUC_SHA}" LIBPPUC_SOURCE_DIR)"
LIBPPUC_FOUND_SHA="$([ -f libppuc/cache.txt ] && cat libppuc/cache.txt || echo "")"

if [ "${LIBPPUC_EXPECTED_SHA}" != "${LIBPPUC_FOUND_SHA}" ]; then
   echo "Building libppuc. Expected: ${LIBPPUC_EXPECTED_SHA}, Found: ${LIBPPUC_FOUND_SHA}"

   rm -rf libppuc
   mkdir libppuc
   cd libppuc

   prepare_dependency_source libppuc "${LIBPPUC_SHA}" "https://github.com/PPUC/libppuc/archive/${LIBPPUC_SHA}.tar.gz" LIBPPUC_SOURCE_DIR
   cd libppuc

   BUILD_TYPE=${BUILD_TYPE} platforms/win-mingw/x64/external.sh
   cmake \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -DPLATFORM=win-mingw \
      -DARCH=x64 \
      -DBUILD_SHARED=ON \
      -DBUILD_STATIC=OFF \
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cd ..

   echo "$LIBPPUC_EXPECTED_SHA" > cache.txt

   cd ..
fi

ppuc_clean_runtime_lib_dir "../third-party/runtime-libs/win-mingw-x64" win-mingw

cp -a libsdldmd/libsdldmd/third-party/build-libs/win-mingw/x64/libSDL364.dll.a ../third-party/build-libs/win-mingw-x64/
cp -a libsdldmd/libsdldmd/third-party/runtime-libs/win-mingw/x64/SDL364.dll ../third-party/runtime-libs/win-mingw-x64/
cp -a libsdldmd/libsdldmd/third-party/include/SDL3 ../third-party/include/

cp -a SDL3_image/SDL_image/build/libSDL3_image64.dll.a ../third-party/build-libs/win-mingw-x64/
cp -a SDL3_image/SDL_image/build/SDL3_image64.dll ../third-party/runtime-libs/win-mingw-x64/
cp -a SDL3_image/SDL_image/include/SDL3_image ../third-party/include/

cp -a SDL3_mixer/SDL_mixer/build/libSDL3_mixer64.dll.a ../third-party/build-libs/win-mingw-x64/
cp -a SDL3_mixer/SDL_mixer/build/SDL3_mixer64.dll ../third-party/runtime-libs/win-mingw-x64/
cp -a SDL3_mixer/SDL_mixer/include/SDL3_mixer ../third-party/include/

PINMAME_BUILD_DIR="pinmame/pinmame/build"
PINMAME_IMPORT_LIB="${PINMAME_BUILD_DIR}/pinmame64.dll.a"
PINMAME_RUNTIME_DLL="${PINMAME_BUILD_DIR}/pinmame64.dll"

if [ ! -f "${PINMAME_IMPORT_LIB}" ]; then
   PINMAME_IMPORT_LIB="${PINMAME_BUILD_DIR}/libpinmame.dll.a"
fi

if [ ! -f "${PINMAME_RUNTIME_DLL}" ]; then
   PINMAME_RUNTIME_DLL="${PINMAME_BUILD_DIR}/libpinmame.dll"
fi

if [ ! -f "${PINMAME_IMPORT_LIB}" ] || [ ! -f "${PINMAME_RUNTIME_DLL}" ]; then
   echo "Could not find PinMAME MinGW build outputs in ${PINMAME_BUILD_DIR}"
   find "${PINMAME_BUILD_DIR}" -maxdepth 2 -type f \( -name '*pinmame*.dll.a' -o -name '*pinmame*.dll' \) -print
   exit 1
fi

cp -a "${PINMAME_IMPORT_LIB}" ../third-party/build-libs/win-mingw-x64/pinmame64.dll.a
cp -a "${PINMAME_RUNTIME_DLL}" ../third-party/runtime-libs/win-mingw-x64/pinmame64.dll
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

if [ -n "${LIBSDLDMD_SHA}" ]; then
   LIBSDLDMD_DMDUTIL_THIRD_PARTY="libsdldmd/libsdldmd/external/libdmdutil/third-party"

   cp -a libsdldmd/libsdldmd/third-party/build-libs/win-mingw/x64/dmdutil64.dll.a ../third-party/build-libs/win-mingw-x64/
   cp -a libsdldmd/libsdldmd/third-party/runtime-libs/win-mingw/x64/dmdutil64.dll ../third-party/runtime-libs/win-mingw-x64/
   cp -a libsdldmd/libsdldmd/third-party/include/DMDUtil ../third-party/include/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/build-libs/win-mingw/x64/libusb64-1.0.dll.a ../third-party/build-libs/win-mingw-x64/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/runtime-libs/win-mingw/x64/libusb64-1.0.dll ../third-party/runtime-libs/win-mingw-x64/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/build-libs/win-mingw/x64/vni64.dll.a ../third-party/build-libs/win-mingw-x64/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/runtime-libs/win-mingw/x64/vni64.dll ../third-party/runtime-libs/win-mingw-x64/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/build-libs/win-mingw/x64/zedmd64.dll.a ../third-party/build-libs/win-mingw-x64/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/runtime-libs/win-mingw/x64/zedmd64.dll ../third-party/runtime-libs/win-mingw-x64/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/include/ZeDMD.h ../third-party/include/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/build-libs/win-mingw/x64/serum64.dll.a ../third-party/build-libs/win-mingw-x64/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/runtime-libs/win-mingw/x64/serum64.dll ../third-party/runtime-libs/win-mingw-x64/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/include/serum.h ../third-party/include/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/include/serum-decode.h ../third-party/include/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/include/vni.h ../third-party/include/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/build-libs/win-mingw/x64/libserialport64.dll.a ../third-party/build-libs/win-mingw-x64/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/runtime-libs/win-mingw/x64/libserialport64-0.dll ../third-party/runtime-libs/win-mingw-x64/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/build-libs/win-mingw/x64/pupdmd64.dll.a ../third-party/build-libs/win-mingw-x64/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/runtime-libs/win-mingw/x64/pupdmd64.dll ../third-party/runtime-libs/win-mingw-x64/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/include/pupdmd.h ../third-party/include/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/build-libs/win-mingw/x64/libsockpp64.dll.a ../third-party/build-libs/win-mingw-x64/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/runtime-libs/win-mingw/x64/libsockpp64.dll ../third-party/runtime-libs/win-mingw-x64/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/include/sockpp ../third-party/include/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/build-libs/win-mingw/x64/libcargs64.dll.a ../third-party/build-libs/win-mingw-x64/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/runtime-libs/win-mingw/x64/libcargs64.dll ../third-party/runtime-libs/win-mingw-x64/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/include/cargs.h ../third-party/include/
   cp -a ${LIBSDLDMD_DMDUTIL_THIRD_PARTY}/include/FrameUtil.h ../third-party/include/
   cp -a libsdldmd/libsdldmd/build/sdldmd64.dll.a ../third-party/build-libs/win-mingw-x64/
   cp -a libsdldmd/libsdldmd/build/sdldmd64.dll ../third-party/runtime-libs/win-mingw-x64/
   cp -a libsdldmd/libsdldmd/include/SDLDMD ../third-party/include/
fi

cp -a libppuc/libppuc/src/PPUC.h ../third-party/include/
cp -a libppuc/libppuc/src/PPUC_structs.h ../third-party/include/
cp -a libppuc/libppuc/third-party/include/yaml-cpp ../third-party/include/
cp -a libppuc/libppuc/third-party/include/io-boards ../third-party/include/
ppuc_stage_doctest
cp -a libppuc/libppuc/build/ppuc64.dll.a ../third-party/build-libs/win-mingw-x64/
cp -a libppuc/libppuc/build/ppuc64.dll ../third-party/runtime-libs/win-mingw-x64/
cp -a libppuc/libppuc/third-party/build-libs/win-mingw/x64/libyaml-cpp.dll.a ../third-party/build-libs/win-mingw-x64/
cp -a libppuc/libppuc/third-party/runtime-libs/win-mingw/x64/libyaml-cpp.dll ../third-party/runtime-libs/win-mingw-x64/

if [ "${PPUC_BUILD_VPINBALL_MEDIA_PLUGINS:-1}" != "0" ]; then
   ppuc_stage_vpinball_source
   VPINBALL_ROOT="$(ppuc_vpinball_root)"
   if [ -f "${VPINBALL_ROOT}/platforms/windows-mingw-x64/external.sh" ]; then
      echo "Preparing VPX media plugin dependencies for PPUC: windows-mingw-x64"
      (
         cd "${VPINBALL_ROOT}"
         BUILD_TYPE=${BUILD_TYPE} ./platforms/windows-mingw-x64/external.sh
      )
   else
      echo "Skipping VPX media plugin externals: unsupported vpinball platform windows-mingw-x64" >&2
   fi
fi

UCRT64_BIN="${MINGW_PREFIX}/bin"
cp -a "${UCRT64_BIN}/libgcc_s_seh-1.dll" ../third-party/runtime-libs/win-mingw-x64/
cp -a "${UCRT64_BIN}/libstdc++-6.dll" ../third-party/runtime-libs/win-mingw-x64/
cp -a "${UCRT64_BIN}/libwinpthread-1.dll" ../third-party/runtime-libs/win-mingw-x64/
