#!/bin/bash

set -e

source ./platforms/config.sh

ppuc_parse_build_args "$@"

ppuc_reset_stale_cmake_cache "${PPUC_SOURCE_ROOT}/build" "${PPUC_SOURCE_ROOT}"

if [ -z "${BUILD_TYPE}" ]; then
   BUILD_TYPE="Release"
fi

BUILD_TYPE=${BUILD_TYPE} ./platforms/win/x86/external.sh
ppuc_touch_changed_headers "${PPUC_SOURCE_ROOT}"

cmake -G "Visual Studio 17 2022" -A Win32 -DPLATFORM=win -DARCH=x86 -B build
cmake --build build --config ${BUILD_TYPE}

rm -rf ppuc
mkdir ppuc

cp build/${BUILD_TYPE}/ppuc-pinmame ppuc/
cp build/${BUILD_TYPE}/ppuc-menu ppuc/
cp build/${BUILD_TYPE}/ppuc-backbox ppuc/
cp build/${BUILD_TYPE}/ppuc-bus ppuc/
cp -P third-party/runtime-libs/win-x86/*.dll ppuc/
cp -R third-party/pinmame-nvram-maps ppuc/
# PPUC's game kit, loaded before a script game's rules (lua/README.md)
rm -rf ppuc/lua && mkdir -p ppuc/lua && cp -R lua/kit ppuc/lua/
ppuc_stage_license_notices
ppuc_stage_vpx_plugin

ppuc_run_host_tests win x86
