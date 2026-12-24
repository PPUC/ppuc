#!/bin/bash

set -e

source ./platforms/config.sh

ppuc_parse_build_args "$@"

ppuc_reset_stale_cmake_cache "${PPUC_SOURCE_ROOT}/build" "${PPUC_SOURCE_ROOT}"

export MACOSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-$(ppuc_macos_deployment_target)}"

BUILD_TYPE=${BUILD_TYPE} ./platforms/macos/arm64/external.sh
ppuc_touch_changed_headers "${PPUC_SOURCE_ROOT}"

cmake \
   -DPLATFORM=macos \
   -DARCH=arm64 \
   -DCMAKE_OSX_DEPLOYMENT_TARGET=${MACOSX_DEPLOYMENT_TARGET} \
   -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
   -B build
cmake --build build

rm -rf ppuc
mkdir ppuc

cp build/ppuc-pinmame ppuc/
cp build/ppuc-menu ppuc/
cp build/ppuc-backbox ppuc/
cp build/ppuc-bus ppuc/
# Built only where SDL_ttf is.
if [ -f build/ppuc-scoreboard-preview ]; then cp build/ppuc-scoreboard-preview ppuc/; fi
if [ -f build/ppuc-video-bench ]; then cp build/ppuc-video-bench ppuc/; fi
if [ -f build/ppuc-video-play ]; then cp build/ppuc-video-play ppuc/; fi
cp -P third-party/runtime-libs/macos-arm64/*.dylib ppuc/
cp -R third-party/pinmame-nvram-maps ppuc/
# PPUC's game kit, loaded before a script game's rules (lua/README.md)
rm -rf ppuc/lua && mkdir -p ppuc/lua && cp -R lua/kit ppuc/lua/
ppuc_stage_espeak_data macos-arm64
ppuc_stage_license_notices
ppuc_stage_vpx_plugin

ppuc_build_vpinball_media_plugins macos arm64

ppuc_build_board_firmware
ppuc_build_board_simulator

ppuc_run_host_tests macos arm64
