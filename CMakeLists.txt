cmake_minimum_required(VERSION 3.25)

set(PLATFORM "win" CACHE STRING "Platform")
set(ARCH "x64" CACHE STRING "Arch")
option(ENABLE_SANITIZERS "Enable AddressSanitizer and UBSan for Debug builds" OFF)
option(PPUC_USE_KMSDMD "Use libkmsdmd instead of SDL/libsdldmd for graphics" OFF)
option(PPUC_BUILD_MENU "Build ppuc-menu" ON)
option(PPUC_BUILD_BACKBOX "Build ppuc-backbox" ON)
option(PPUC_BUILD_TESTS "Build unit tests" OFF)
# Only VPX's PPUC plugin (platforms/vpx-plugin.sh): for the platforms VPX runs
# on and ppuc-pinmame is not built for, MSVC Windows among them. Needs Lua,
# yaml-cpp and vpinball's plugin headers staged, nothing else.
option(PPUC_ONLY_VPX_PLUGIN "Build only the PPUC plugin for Visual Pinball X" OFF)
if(PPUC_ONLY_VPX_PLUGIN AND PPUC_BUILD_TESTS)
   message(FATAL_ERROR "PPUC_ONLY_VPX_PLUGIN builds no tests; turn PPUC_BUILD_TESTS off")
endif()

message(STATUS "PLATFORM: ${PLATFORM}")
message(STATUS "ARCH: ${ARCH}")
message(STATUS "ENABLE_SANITIZERS: ${ENABLE_SANITIZERS}")
message(STATUS "PPUC_USE_KMSDMD: ${PPUC_USE_KMSDMD}")
message(STATUS "PPUC_BUILD_MENU: ${PPUC_BUILD_MENU}")
message(STATUS "PPUC_BUILD_BACKBOX: ${PPUC_BUILD_BACKBOX}")
message(STATUS "PPUC_BUILD_TESTS: ${PPUC_BUILD_TESTS}")

if(PLATFORM STREQUAL "macos" AND NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET)
   if(DEFINED ENV{MACOSX_DEPLOYMENT_TARGET} AND NOT "$ENV{MACOSX_DEPLOYMENT_TARGET}" STREQUAL "")
      set(CMAKE_OSX_DEPLOYMENT_TARGET "$ENV{MACOSX_DEPLOYMENT_TARGET}")
   else()
      # The same pinned floor platforms/config.sh uses, and for the same reasons:
      # the SDK is not a deployment target, and a machine-derived one makes the
      # binaries unportable. A build driven by platforms/macos/*/build.sh always
      # passes the value explicitly; this is only for a bare cmake invocation.
      set(CMAKE_OSX_DEPLOYMENT_TARGET "14.0")
   endif()
endif()

file(READ src/ppuc_version.h version)
string(REGEX MATCH "PPUC_EXECUTABLE_VERSION_MAJOR[ ]+([0-9]+)" _tmp ${version})
set(VERSION_MAJOR "${CMAKE_MATCH_1}")
string(REGEX MATCH "PPUC_EXECUTABLE_VERSION_MINOR[ ]+([0-9]+)" _tmp ${version})
set(VERSION_MINOR "${CMAKE_MATCH_1}")
string(REGEX MATCH "PPUC_EXECUTABLE_VERSION_PATCH[ ]+([0-9]+)" _tmp ${version})
set(VERSION_PATCH "${CMAKE_MATCH_1}")

project(ppuc_executable VERSION "${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_PATCH}"
   DESCRIPTION "Pinball Power-Up Controller (PPUC)")

# The commit this build is made from, printed at startup and so in every log. A
# packaged build passes the commit it fetched (the buildroot recipe does);
# otherwise it is read from git here, at configure time, marked -dirty when the
# tree has uncommitted changes.
set(PPUC_GIT_SHA "" CACHE STRING "Commit ppuc is built from; read from git when empty")
if(PPUC_GIT_SHA STREQUAL "")
   find_package(Git QUIET)
   if(GIT_FOUND)
      # Only this project's own checkout. Unpacked inside another repository,
      # as buildroot does inside the image's, git would answer for that one.
      execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${CMAKE_CURRENT_SOURCE_DIR}" rev-parse --show-toplevel
         OUTPUT_VARIABLE _ppuc_toplevel OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
      file(REAL_PATH "${CMAKE_CURRENT_SOURCE_DIR}" _ppuc_source_real)
      if(_ppuc_toplevel)
         file(REAL_PATH "${_ppuc_toplevel}" _ppuc_toplevel)
      endif()
      execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${CMAKE_CURRENT_SOURCE_DIR}" rev-parse HEAD
         OUTPUT_VARIABLE _ppuc_sha OUTPUT_STRIP_TRAILING_WHITESPACE
         RESULT_VARIABLE _ppuc_sha_result ERROR_QUIET)
      if(_ppuc_sha_result EQUAL 0 AND "${_ppuc_toplevel}" STREQUAL "${_ppuc_source_real}")
         set(_ppuc_effective_sha "${_ppuc_sha}")
         execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${CMAKE_CURRENT_SOURCE_DIR}" diff --quiet HEAD
            RESULT_VARIABLE _ppuc_dirty ERROR_QUIET)
         if(NOT _ppuc_dirty EQUAL 0)
            string(APPEND _ppuc_effective_sha "-dirty")
         endif()
      endif()
   endif()
else()
   set(_ppuc_effective_sha "${PPUC_GIT_SHA}")
endif()
if(NOT _ppuc_effective_sha)
   set(_ppuc_effective_sha "unknown")
endif()
message(STATUS "PPUC_GIT_SHA: ${_ppuc_effective_sha}")
add_compile_definitions(PPUC_EXECUTABLE_SHA="${_ppuc_effective_sha}")

if(PLATFORM STREQUAL "win")
   if(ARCH STREQUAL "x86")
      add_compile_definitions(WIN32)
   endif()
elseif(PLATFORM STREQUAL "win-mingw")
   add_compile_options(-Wa,-mbig-obj)
elseif(PLATFORM STREQUAL "macos")
   if (ARCH STREQUAL "arm64")
      set(CMAKE_OSX_ARCHITECTURES arm64)
   elseif(ARCH STREQUAL "x64")
      set(CMAKE_OSX_ARCHITECTURES x86_64)
   endif()
   set(CMAKE_BUILD_WITH_INSTALL_RPATH TRUE)
   set(CMAKE_INSTALL_RPATH "@executable_path")
elseif(PLATFORM STREQUAL "linux")
   set(CMAKE_BUILD_WITH_INSTALL_RPATH TRUE)
   set(CMAKE_INSTALL_RPATH "$ORIGIN")
elseif(PLATFORM STREQUAL "wasm")
   # VPX's web build (platforms/vpx-plugin.sh wasm wasm64): only the plugin, as
   # a static library VPX links into its own executable, compiled as VPX
   # compiles everything there (wasm64, threads, WebAssembly exceptions).
   if(NOT PPUC_ONLY_VPX_PLUGIN)
      message(FATAL_ERROR "PLATFORM wasm builds only VPX's PPUC plugin: pass -DPPUC_ONLY_VPX_PLUGIN=ON")
   endif()
   add_compile_options(-pthread -fwasm-exceptions -m64)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_C_STANDARD 99)

set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_C_VISIBILITY_PRESET hidden)

set(PPUC_INCLUDE_DIRS "")
set(PPUC_STAGED_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third-party/include")
set(PPUC_STAGED_BUILD_LIB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third-party/build-libs/${PLATFORM}-${ARCH}")
set(PPUC_STAGED_RUNTIME_LIB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third-party/runtime-libs/${PLATFORM}-${ARCH}")

if(PPUC_ONLY_VPX_PLUGIN AND MSVC)
   # The C and C++ runtime linked in, as VPX and its own plugins link it
   # (MSVC_RUNTIME_LIBRARY in its make/CMakeLists_*.txt): the plugin then needs
   # no Visual C++ Redistributable on the player's computer. yaml-cpp is built
   # the same way (platforms/vpx-plugin.sh, YAML_MSVC_SHARED_RT=OFF).
   set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

if(PPUC_ONLY_VPX_PLUGIN)
   # The plugin draws with VPX's SDL; libsdldmd and libkmsdmd are the
   # executables'.
elseif(PPUC_USE_KMSDMD)
   find_path(PPUC_KMSDMD_INCLUDE_DIR
      NAMES KMSDMD/KMSDMD.h
      PATHS "${PPUC_STAGED_INCLUDE_DIR}"
   )

   if(NOT PPUC_KMSDMD_INCLUDE_DIR)
      find_path(PPUC_KMSDMD_INCLUDE_DIR NAMES KMSDMD/KMSDMD.h)
   endif()

   if(NOT PPUC_KMSDMD_INCLUDE_DIR)
      message(FATAL_ERROR "Could not find KMSDMD headers (expected KMSDMD/KMSDMD.h).")
   endif()

   list(APPEND PPUC_INCLUDE_DIRS "${PPUC_KMSDMD_INCLUDE_DIR}")
   message(STATUS "KMSDMD include dir: ${PPUC_KMSDMD_INCLUDE_DIR}")
else()
   find_path(PPUC_SDLDMD_INCLUDE_DIR
      NAMES SDLDMD/SDLDMD.h
      PATHS "${PPUC_STAGED_INCLUDE_DIR}"
   )

   if(NOT PPUC_SDLDMD_INCLUDE_DIR)
      find_path(PPUC_SDLDMD_INCLUDE_DIR NAMES SDLDMD/SDLDMD.h)
   endif()

   if(NOT PPUC_SDLDMD_INCLUDE_DIR)
      message(FATAL_ERROR "Could not find SDLDMD headers (expected SDLDMD/SDLDMD.h).")
   endif()

   list(APPEND PPUC_INCLUDE_DIRS "${PPUC_SDLDMD_INCLUDE_DIR}")
   message(STATUS "SDLDMD include dir: ${PPUC_SDLDMD_INCLUDE_DIR}")
endif()
# A platform's own headers, searched before the shared ones: the WebAssembly
# plugin's SDL headers are VPX's revisions and must not replace those the macOS
# or Linux build staged into third-party/include on the same machine.
set(PPUC_PLATFORM_INCLUDE_DIR "${PPUC_STAGED_BUILD_LIB_DIR}/include")
if(EXISTS "${PPUC_PLATFORM_INCLUDE_DIR}")
   list(APPEND PPUC_INCLUDE_DIRS "${PPUC_PLATFORM_INCLUDE_DIR}")
endif()
if(EXISTS "${PPUC_STAGED_INCLUDE_DIR}")
   list(APPEND PPUC_INCLUDE_DIRS "${PPUC_STAGED_INCLUDE_DIR}")
endif()

# SDL_ttf comes from the VPX media dependencies, which are only built where the
# VPX plugins are (macOS and Linux). Found rather than assumed, so a platform
# without it still builds; the firmware update screen then shows its bar and
# colour without words.
find_path(PPUC_SDL3_TTF_INCLUDE_DIR
   NAMES SDL3_ttf/SDL_ttf.h
   PATHS "${PPUC_PLATFORM_INCLUDE_DIR}" "${PPUC_STAGED_INCLUDE_DIR}"
   NO_CMAKE_FIND_ROOT_PATH
)
if(PPUC_SDL3_TTF_INCLUDE_DIR)
   set(PPUC_HAVE_SDL3_TTF ON)
   message(STATUS "SDL3_ttf: ${PPUC_SDL3_TTF_INCLUDE_DIR}")
else()
   set(PPUC_HAVE_SDL3_TTF OFF)
   message(STATUS "SDL3_ttf: not found, firmware update screen will have no text")
endif()
list(APPEND PPUC_INCLUDE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/src")
get_filename_component(PPUC_REAL_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}" REALPATH)
# PPUC's game kit in this source tree: the last place ppuc looks for it
# (runtime/RulesScripts.cpp FindLuaKit), for a build run from here.
# In VPX's web build there is no plugin folder: VPX's link step preloads the kit
# into its virtual file system at /plugins/ppuc/lua/kit.
if(PLATFORM STREQUAL "wasm")
   add_compile_definitions(PPUC_LUA_KIT_DIR="/plugins/ppuc/lua/kit")
else()
   add_compile_definitions(PPUC_LUA_KIT_DIR="${PPUC_REAL_SOURCE_DIR}/lua/kit")
endif()
if(NOT DEFINED PPUC_VPINBALL_DIR OR PPUC_VPINBALL_DIR STREQUAL "")
   set(PPUC_VPINBALL_DIR "${PPUC_REAL_SOURCE_DIR}/../vpinball")
   if(DEFINED ENV{PPUC_LOCAL_DEPS_ROOT} AND EXISTS "$ENV{PPUC_LOCAL_DEPS_ROOT}/vpinball")
      set(PPUC_VPINBALL_DIR "$ENV{PPUC_LOCAL_DEPS_ROOT}/vpinball")
   elseif(EXISTS "${PPUC_REAL_SOURCE_DIR}/external/vpinball/vpinball")
      set(PPUC_VPINBALL_DIR "${PPUC_REAL_SOURCE_DIR}/external/vpinball/vpinball")
   endif()
endif()
get_filename_component(PPUC_VPINBALL_DIR "${PPUC_VPINBALL_DIR}" ABSOLUTE BASE_DIR "${PPUC_REAL_SOURCE_DIR}")
# plugins/pup/PUPPlugin.h is deliberately absent: PUPPI_MSG_QUEUE_EVENT was a
# PPUC-only addition to the fork and does not exist upstream. PUP now discovers
# controller state from the bus instead of being pushed events.
set(PPUC_REQUIRED_VPINBALL_PLUGIN_FILES
   "${PPUC_VPINBALL_DIR}/plugins/plugins/MsgPlugin.h"
   "${PPUC_VPINBALL_DIR}/plugins/plugins/MsgPluginManager.h"
   "${PPUC_VPINBALL_DIR}/plugins/plugins/MsgPluginManager.cpp"
   "${PPUC_VPINBALL_DIR}/plugins/plugins/ControllerPlugin.h"
   "${PPUC_VPINBALL_DIR}/plugins/plugins/ScriptablePlugin.h"
   "${PPUC_VPINBALL_DIR}/plugins/plugins/LoggingPlugin.h"
   "${PPUC_VPINBALL_DIR}/plugins/plugins/VPXPlugin.h"
)
# Only in PPUC's vpinball fork, and only the executables use it (CpuLedBridge.h).
# VPX's plugin also builds against VPX's own repository, as vpinball-web does.
if(NOT PPUC_ONLY_VPX_PLUGIN)
   list(APPEND PPUC_REQUIRED_VPINBALL_PLUGIN_FILES "${PPUC_VPINBALL_DIR}/plugins/plugins/LedStripPlugin.h")
endif()
foreach(PPUC_REQUIRED_VPINBALL_PLUGIN_FILE IN LISTS PPUC_REQUIRED_VPINBALL_PLUGIN_FILES)
   if(NOT EXISTS "${PPUC_REQUIRED_VPINBALL_PLUGIN_FILE}")
      message(FATAL_ERROR
         "Could not find required vpinball plugin SDK file: ${PPUC_REQUIRED_VPINBALL_PLUGIN_FILE}. "
         "Run the platform external.sh script first.")
   endif()
endforeach()

# The plugin SDK replaced the split GetInputs/GetDevices messages with a single
# unified state API. Building against the old header fails deep inside
# MediaPluginHost with errors that say nothing about the pin, so check here.
file(READ "${PPUC_VPINBALL_DIR}/plugins/plugins/ControllerPlugin.h" PPUC_CTLPI_HEADER)
if(NOT PPUC_CTLPI_HEADER MATCHES "CTLPI_STATE_GET_SRC_MSG")
   message(FATAL_ERROR
      "vpinball plugin SDK is too old: ControllerPlugin.h has no unified state API. "
      "Bump VPINBALL_SHA in platforms/config.sh and re-run external.sh.")
endif()
unset(PPUC_CTLPI_HEADER)
list(APPEND PPUC_INCLUDE_DIRS
   "${PPUC_VPINBALL_DIR}/plugins"
   "${PPUC_VPINBALL_DIR}/third-party/include"
)
message(STATUS "Media plugin host: enabled (${PPUC_VPINBALL_DIR})")

if(NOT PPUC_ONLY_VPX_PLUGIN)
# The VPX plugin bus (MsgPluginManager and the host side of the plugin APIs),
# shared with the ColorizingDMD editor: github.com/PPUC/libvpxhost, staged by
# external.sh at LIBVPXHOST_SHA. Built against the same plugin SDK as
# everything else here.
if(NOT DEFINED PPUC_LIBVPXHOST_DIR OR PPUC_LIBVPXHOST_DIR STREQUAL "")
   set(PPUC_LIBVPXHOST_DIR "${PPUC_REAL_SOURCE_DIR}/external/libvpxhost/libvpxhost")
endif()
if(NOT EXISTS "${PPUC_LIBVPXHOST_DIR}/CMakeLists.txt")
   message(FATAL_ERROR
      "Could not find libvpxhost in ${PPUC_LIBVPXHOST_DIR}. Run the platform external.sh script first.")
endif()
set(VPXHOST_VPINBALL_DIR "${PPUC_VPINBALL_DIR}" CACHE PATH "vpinball checkout providing the plugin SDK" FORCE)
set(VPXHOST_BUILD_TESTS OFF CACHE BOOL "Build the libvpxhost tests" FORCE)
# Since vpinball bc03310 PUP and FlexDMD ask the host to decode their videos
# (MediaPlugin.h). libvpxhost's vpxhost::media does it on the FFmpeg external.sh
# builds for the VPX plugins and stages into PPUC's runtime libraries; without
# that FFmpeg (or with an older vpinball) the host has no MediaAPI.
set(PPUC_VPXHOST_TARGET vpxhost::vpxhost)
if(EXISTS "${PPUC_VPINBALL_DIR}/src/media/MediaPlayer.cpp"
   AND EXISTS "${PPUC_VPINBALL_DIR}/plugins/plugins/MediaPlugin.h"
   AND EXISTS "${PPUC_VPINBALL_DIR}/third-party/include/libavcodec/avcodec.h")
   set(VPXHOST_BUILD_MEDIA ON CACHE BOOL "Build vpxhost::media" FORCE)
   set(VPXHOST_FFMPEG_INCLUDE_DIR "${PPUC_VPINBALL_DIR}/third-party/include" CACHE PATH "FFmpeg headers" FORCE)
   set(VPXHOST_FFMPEG_LIBRARY_DIR "${PPUC_STAGED_RUNTIME_LIB_DIR}" CACHE PATH "FFmpeg libraries" FORCE)
   set(PPUC_VPXHOST_TARGET vpxhost::media)
   add_compile_definitions(PPUC_HAS_VPXHOST_MEDIA=1)
   message(STATUS "Media decoding for plugins: enabled (FFmpeg from ${PPUC_VPINBALL_DIR}/third-party)")
else()
   set(VPXHOST_BUILD_MEDIA OFF CACHE BOOL "Build vpxhost::media" FORCE)
   message(STATUS "Media decoding for plugins: disabled (no FFmpeg staged, or vpinball without MediaPlugin.h)")
endif()
add_subdirectory("${PPUC_LIBVPXHOST_DIR}" "${CMAKE_BINARY_DIR}/libvpxhost" EXCLUDE_FROM_ALL)

# miniz, for game packages (src/GamePackage.cpp): staged by the platform scripts
# (ppuc_stage_miniz_source) and compiled in, its symbols not exported.
set(PPUC_MINIZ_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third-party/miniz-src")
if(NOT EXISTS "${PPUC_MINIZ_SOURCE_DIR}/miniz_zip.c")
   message(FATAL_ERROR "miniz is not staged in ${PPUC_MINIZ_SOURCE_DIR}: run the platform's "
                       "external.sh (or build.sh) first")
endif()
add_library(ppuc_miniz OBJECT
   "${PPUC_MINIZ_SOURCE_DIR}/miniz.c"
   "${PPUC_MINIZ_SOURCE_DIR}/miniz_tdef.c"
   "${PPUC_MINIZ_SOURCE_DIR}/miniz_tinfl.c"
   "${PPUC_MINIZ_SOURCE_DIR}/miniz_zip.c"
)
target_include_directories(ppuc_miniz PUBLIC "${PPUC_MINIZ_SOURCE_DIR}")
set_target_properties(ppuc_miniz PROPERTIES C_VISIBILITY_PRESET hidden POSITION_INDEPENDENT_CODE ON)
if(MSVC)
   target_compile_options(ppuc_miniz PRIVATE /w)
else()
   target_compile_options(ppuc_miniz PRIVATE -w)
endif()
endif() # NOT PPUC_ONLY_VPX_PLUGIN: libvpxhost and miniz are the executables'

set(PPUC_LUA_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third-party/lua-src")
set(PPUC_LUA_INCLUDE_DIR "" CACHE PATH "Lua include directory")
set(PPUC_LUA_LIBRARY "" CACHE FILEPATH "Lua library")
set(PPUC_LUA_SOURCES "")
if(EXISTS "${PPUC_LUA_SOURCE_DIR}/lua.h")
   set(PPUC_LUA_INCLUDE_DIR "${PPUC_LUA_SOURCE_DIR}")
   set(PPUC_LUA_SOURCES
      "${PPUC_LUA_SOURCE_DIR}/lapi.c"
      "${PPUC_LUA_SOURCE_DIR}/lauxlib.c"
      "${PPUC_LUA_SOURCE_DIR}/lbaselib.c"
      "${PPUC_LUA_SOURCE_DIR}/lcode.c"
      "${PPUC_LUA_SOURCE_DIR}/lcorolib.c"
      "${PPUC_LUA_SOURCE_DIR}/lctype.c"
      "${PPUC_LUA_SOURCE_DIR}/ldblib.c"
      "${PPUC_LUA_SOURCE_DIR}/ldebug.c"
      "${PPUC_LUA_SOURCE_DIR}/ldo.c"
      "${PPUC_LUA_SOURCE_DIR}/ldump.c"
      "${PPUC_LUA_SOURCE_DIR}/lfunc.c"
      "${PPUC_LUA_SOURCE_DIR}/lgc.c"
      "${PPUC_LUA_SOURCE_DIR}/linit.c"
      "${PPUC_LUA_SOURCE_DIR}/liolib.c"
      "${PPUC_LUA_SOURCE_DIR}/llex.c"
      "${PPUC_LUA_SOURCE_DIR}/lmathlib.c"
      "${PPUC_LUA_SOURCE_DIR}/lmem.c"
      "${PPUC_LUA_SOURCE_DIR}/loadlib.c"
      "${PPUC_LUA_SOURCE_DIR}/lobject.c"
      "${PPUC_LUA_SOURCE_DIR}/lopcodes.c"
      "${PPUC_LUA_SOURCE_DIR}/loslib.c"
      "${PPUC_LUA_SOURCE_DIR}/lparser.c"
      "${PPUC_LUA_SOURCE_DIR}/lstate.c"
      "${PPUC_LUA_SOURCE_DIR}/lstring.c"
      "${PPUC_LUA_SOURCE_DIR}/lstrlib.c"
      "${PPUC_LUA_SOURCE_DIR}/ltable.c"
      "${PPUC_LUA_SOURCE_DIR}/ltablib.c"
      "${PPUC_LUA_SOURCE_DIR}/ltm.c"
      "${PPUC_LUA_SOURCE_DIR}/lundump.c"
      "${PPUC_LUA_SOURCE_DIR}/lutf8lib.c"
      "${PPUC_LUA_SOURCE_DIR}/lvm.c"
      "${PPUC_LUA_SOURCE_DIR}/lzio.c"
   )
   message(STATUS "Lua source dir: ${PPUC_LUA_SOURCE_DIR}")
else()
   if(NOT PPUC_LUA_INCLUDE_DIR)
      find_path(PPUC_LUA_INCLUDE_DIR
         NAMES lua.h
         PATHS
            "${PPUC_STAGED_INCLUDE_DIR}"
            "${PPUC_STAGED_INCLUDE_DIR}/lua"
            "${PPUC_STAGED_INCLUDE_DIR}/lua5.4"
            "${PPUC_STAGED_INCLUDE_DIR}/lua54"
      )
   endif()
   if(NOT PPUC_LUA_INCLUDE_DIR)
      find_path(PPUC_LUA_INCLUDE_DIR
         NAMES lua.h
         PATH_SUFFIXES lua5.4 lua54 lua
      )
   endif()

   if(NOT PPUC_LUA_LIBRARY)
      find_library(PPUC_LUA_LIBRARY
         NAMES lua54 lua5.4 lua
         PATHS
            "${PPUC_STAGED_BUILD_LIB_DIR}"
            "${PPUC_STAGED_RUNTIME_LIB_DIR}"
      )
   endif()
   if(NOT PPUC_LUA_LIBRARY)
      find_library(PPUC_LUA_LIBRARY
         NAMES lua54 lua5.4 lua
      )
   endif()

   if(NOT PPUC_LUA_INCLUDE_DIR OR NOT PPUC_LUA_LIBRARY)
      message(FATAL_ERROR "Could not find Lua source, headers, or library. Run the platform external.sh script first.")
   endif()

   message(STATUS "Lua include dir: ${PPUC_LUA_INCLUDE_DIR}")
   message(STATUS "Lua library: ${PPUC_LUA_LIBRARY}")
endif()

list(APPEND PPUC_INCLUDE_DIRS "${PPUC_LUA_INCLUDE_DIR}")

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
   if(ENABLE_SANITIZERS AND (PLATFORM STREQUAL "macos" OR PLATFORM STREQUAL "linux"))
      set(SANITIZER_FLAGS -fsanitize=address,undefined)
      add_compile_options(${SANITIZER_FLAGS} -fno-omit-frame-pointer -g)
      add_link_options(${SANITIZER_FLAGS})
   endif()
endif()

set(PPUC_YAML_CPP_LINK_LIBRARY yaml-cpp)
if(PLATFORM STREQUAL "wasm")
   # Static, staged by platforms/vpx-plugin.sh; VPX's link step links it.
   set(PPUC_YAML_CPP_LINK_LIBRARY "${PPUC_STAGED_BUILD_LIB_DIR}/libyaml-cpp.a")
   if(NOT EXISTS "${PPUC_YAML_CPP_LINK_LIBRARY}")
      message(FATAL_ERROR "Could not find ${PPUC_YAML_CPP_LINK_LIBRARY}. Run platforms/vpx-plugin.sh wasm wasm64.")
   endif()
elseif(NOT (PLATFORM STREQUAL "win" OR PLATFORM STREQUAL "win-mingw"))
   file(GLOB PPUC_STAGED_YAML_CPP_LIBS
      "${PPUC_STAGED_RUNTIME_LIB_DIR}/libyaml-cpp${CMAKE_SHARED_LIBRARY_SUFFIX}"
      "${PPUC_STAGED_RUNTIME_LIB_DIR}/libyaml-cpp${CMAKE_SHARED_LIBRARY_SUFFIX}.*"
   )
   list(SORT PPUC_STAGED_YAML_CPP_LIBS)
   if(PPUC_STAGED_YAML_CPP_LIBS)
      list(GET PPUC_STAGED_YAML_CPP_LIBS 0 PPUC_YAML_CPP_LINK_LIBRARY)
      message(STATUS "yaml-cpp library: ${PPUC_YAML_CPP_LINK_LIBRARY}")
   else()
      find_library(PPUC_SYSTEM_YAML_CPP_LIBRARY NAMES yaml-cpp)
      if(PPUC_SYSTEM_YAML_CPP_LIBRARY)
         set(PPUC_YAML_CPP_LINK_LIBRARY "${PPUC_SYSTEM_YAML_CPP_LIBRARY}")
         message(STATUS "yaml-cpp library: ${PPUC_YAML_CPP_LINK_LIBRARY}")
      else()
         message(FATAL_ERROR "Could not find yaml-cpp library. Run the platform external.sh script first.")
      endif()
   endif()
endif()

if(NOT PPUC_ONLY_VPX_PLUGIN)
add_executable(ppuc-pinmame
   src/Adjustments.cpp
   src/scoreboard/BurnEffect.cpp
   src/scoreboard/Scoreboard.cpp
   src/scoreboard/ScoreboardModel.cpp
   src/scoreboard/ScoreboardYaml.cpp
   src/CoinDoor.cpp
   src/CpuLedBridge.cpp
   src/MachineState.cpp
   src/SwitchReport.cpp
   src/AttractSlides.cpp
   src/BallTroughWatch.cpp
   src/HealthLog.cpp
   src/SwitchHold.cpp
   src/LedStringWalk.cpp
   src/LedStringWalkYaml.cpp
   src/PlayfieldMap.cpp
   src/AttractSlidesLoader.cpp
   src/AudioLanes.cpp
   src/AudioMixer.cpp
   src/AudioOutput.cpp
   src/Uf2Image.cpp
   src/FirmwarePolicy.cpp
   src/LuaGameApi.cpp
   src/LuaRulesEngine.cpp
   src/LuaVideoApi.cpp
   src/AltSoundCommand.cpp
   src/MediaPluginHost.cpp
   src/PluginDir.cpp
   src/DmdSampler.cpp
   src/DmdSourceProvider.cpp
   src/DmdSourceSelect.cpp
   src/RomSpeedTracker.cpp
   src/PluginEngine.cpp
   src/SegmentDigitDecode.cpp
   src/ScriptObject.cpp
   src/PinmameNvramMapLoader.cpp
   src/PinmameNvramTracking.cpp
   src/ScriptEngine.cpp
   src/dmd/DmdCanvas.cpp
   src/dmd/DmdDefaultScreen.cpp
   src/tools/ServiceNotice.cpp
   src/dmd/DmdRenderer.cpp
   src/game/BenchBalls.cpp
   src/game/BenchBallsYaml.cpp
   src/game/GameConfigYaml.cpp
   src/game/GameCore.cpp
   src/game/PlayfieldAssist.cpp
   src/runtime/GameRulesBridge.cpp
   src/runtime/InterceptorOutputs.cpp
   src/runtime/MachineAdjustments.cpp
   src/runtime/MachineStore.cpp
   src/runtime/RulesScripts.cpp
   ${PPUC_LUA_SOURCES}
   src/SpeechCliSupport.cpp
   src/SpeechService.cpp
   src/tools/AdjustmentsTool.cpp
   src/tools/ToolsCanvas.cpp
   src/GamePackage.cpp
   src/TableFolder.cpp
   src/ppuc.cpp
)

target_include_directories(ppuc-pinmame PUBLIC
   ${PPUC_INCLUDE_DIRS}
)

target_compile_definitions(ppuc-pinmame PRIVATE
   PPUC_RUNTIME_LIB_SUBDIR="${PLATFORM}-${ARCH}"
)
target_link_libraries(ppuc-pinmame PRIVATE ${PPUC_VPXHOST_TARGET} ppuc_miniz)

if(PPUC_USE_KMSDMD)
   target_compile_definitions(ppuc-pinmame PRIVATE PPUC_USE_KMSDMD=1)
endif()

set(PPUC_HAS_FLITE_HEADERS FALSE)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third-party/include/flite/flite.h" OR
   EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third-party/include/flite/flite/flite.h")
   set(PPUC_HAS_FLITE_HEADERS TRUE)
endif()

set(PPUC_HAS_FLITE_LIBS FALSE)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third-party/build-libs/${PLATFORM}-${ARCH}/libflite.a" AND
   EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third-party/build-libs/${PLATFORM}-${ARCH}/libflite_cmu_us_kal.a" AND
   EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third-party/build-libs/${PLATFORM}-${ARCH}/libflite_cmulex.a" AND
   EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third-party/build-libs/${PLATFORM}-${ARCH}/libflite_usenglish.a")
   set(PPUC_HAS_FLITE_LIBS TRUE)
endif()

set(PPUC_ENABLE_FLITE FALSE)
if(PPUC_HAS_FLITE_HEADERS AND PPUC_HAS_FLITE_LIBS)
   set(PPUC_ENABLE_FLITE TRUE)
   message(STATUS "Flite speech backend: enabled")
elseif(PPUC_HAS_FLITE_HEADERS OR PPUC_HAS_FLITE_LIBS)
   message(WARNING "Flite speech backend: disabled due to incomplete staged artifacts")
else()
   message(STATUS "Flite speech backend: disabled")
endif()

if(PPUC_ENABLE_FLITE)
   target_compile_definitions(ppuc-pinmame PRIVATE PPUC_HAS_FLITE)
   target_sources(ppuc-pinmame PRIVATE
      src/FliteSpeechService.cpp
   )
endif()

find_path(PPUC_ESPEAK_NG_INCLUDE_DIR
   NAMES espeak-ng/speak_lib.h espeak-ng/espeak-ng/speak_lib.h
   PATHS "${PPUC_STAGED_INCLUDE_DIR}"
)

find_library(PPUC_ESPEAK_NG_LIBRARY
   NAMES espeak-ng
   PATHS "${CMAKE_CURRENT_SOURCE_DIR}/third-party/runtime-libs/${PLATFORM}-${ARCH}"
)

set(PPUC_ENABLE_ESPEAK_NG FALSE)
if(PPUC_ESPEAK_NG_INCLUDE_DIR AND PPUC_ESPEAK_NG_LIBRARY)
   set(PPUC_ENABLE_ESPEAK_NG TRUE)
   message(STATUS "espeak-ng speech backend: enabled")
elseif(PPUC_ESPEAK_NG_INCLUDE_DIR OR PPUC_ESPEAK_NG_LIBRARY)
   message(WARNING "espeak-ng speech backend: disabled due to incomplete staged artifacts")
else()
   message(STATUS "espeak-ng speech backend: disabled")
endif()

set(PPUC_HAS_SDL3_MIXER_HEADERS FALSE)
find_path(PPUC_SDL3_MIXER_INCLUDE_DIR
   NAMES SDL3_mixer/SDL_mixer.h
   PATHS "${PPUC_STAGED_INCLUDE_DIR}"
)
if(NOT PPUC_SDL3_MIXER_INCLUDE_DIR)
   find_path(PPUC_SDL3_MIXER_INCLUDE_DIR
      NAMES SDL3_mixer/SDL_mixer.h
   )
endif()
if(PPUC_SDL3_MIXER_INCLUDE_DIR)
   set(PPUC_HAS_SDL3_MIXER_HEADERS TRUE)
   list(APPEND PPUC_INCLUDE_DIRS "${PPUC_SDL3_MIXER_INCLUDE_DIR}")
endif()

set(PPUC_HAS_SDL3_MIXER_LIBS FALSE)
set(PPUC_SDL3_MIXER_LINK_NAME "")
if(PLATFORM STREQUAL "win")
   if(ARCH STREQUAL "x64")
      if(EXISTS "${PPUC_STAGED_BUILD_LIB_DIR}/SDL3_mixer64.lib")
         set(PPUC_HAS_SDL3_MIXER_LIBS TRUE)
         set(PPUC_SDL3_MIXER_LINK_NAME SDL3_mixer64)
      endif()
   else()
      if(EXISTS "${PPUC_STAGED_BUILD_LIB_DIR}/SDL3_mixer.lib")
         set(PPUC_HAS_SDL3_MIXER_LIBS TRUE)
         set(PPUC_SDL3_MIXER_LINK_NAME SDL3_mixer)
      endif()
   endif()
elseif(PLATFORM STREQUAL "win-mingw")
   if(ARCH STREQUAL "x64")
      if(EXISTS "${PPUC_STAGED_BUILD_LIB_DIR}/libSDL3_mixer64.dll.a")
         set(PPUC_HAS_SDL3_MIXER_LIBS TRUE)
         set(PPUC_SDL3_MIXER_LINK_NAME SDL3_mixer64)
      endif()
   endif()
else()
   find_library(PPUC_SDL3_MIXER_LIBRARY
      NAMES SDL3_mixer
      PATHS "${PPUC_STAGED_RUNTIME_LIB_DIR}"
   )
   if(NOT PPUC_SDL3_MIXER_LIBRARY)
      find_library(PPUC_SDL3_MIXER_LIBRARY
         NAMES SDL3_mixer
      )
   endif()
   if(PPUC_SDL3_MIXER_LIBRARY)
      set(PPUC_HAS_SDL3_MIXER_LIBS TRUE)
      set(PPUC_SDL3_MIXER_LINK_NAME SDL3_mixer)
   endif()
endif()

set(PPUC_ENABLE_SDL3_MIXER FALSE)
if(PPUC_HAS_SDL3_MIXER_HEADERS AND PPUC_HAS_SDL3_MIXER_LIBS)
   set(PPUC_ENABLE_SDL3_MIXER TRUE)
   message(STATUS "SDL3_mixer background music: enabled")
elseif(PPUC_HAS_SDL3_MIXER_HEADERS OR PPUC_HAS_SDL3_MIXER_LIBS)
   message(WARNING "SDL3_mixer background music: disabled due to incomplete staged artifacts")
else()
   message(STATUS "SDL3_mixer background music: disabled")
endif()

if(PPUC_ENABLE_ESPEAK_NG)
   target_compile_definitions(ppuc-pinmame PRIVATE PPUC_HAS_ESPEAK_NG)
   target_sources(ppuc-pinmame PRIVATE
      src/ESpeakNgSpeechService.cpp
   )
endif()
if(PPUC_ENABLE_SDL3_MIXER)
   target_compile_definitions(ppuc-pinmame PRIVATE PPUC_HAS_SDL3_MIXER)
endif()
if(PPUC_HAVE_SDL3_TTF)
   target_compile_definitions(ppuc-pinmame PRIVATE PPUC_HAS_SDL3_TTF)
   target_link_libraries(ppuc-pinmame LINK_PUBLIC SDL3_ttf)
endif()

if(PLATFORM STREQUAL "win" OR PLATFORM STREQUAL "win-mingw")
   target_link_directories(ppuc-pinmame PUBLIC
      third-party/build-libs/${PLATFORM}-${ARCH}
      third-party/runtime-libs/${PLATFORM}-${ARCH}
   )
   if(ARCH STREQUAL "x64")
      target_link_libraries(ppuc-pinmame LINK_PUBLIC
         ppuc64
         dmdutil64
         sdldmd64
         cargs64
         SDL364
         SDL3_image64
         yaml-cpp
         ${PPUC_LUA_LIBRARY}
         ws2_32
      )
   else()
      target_link_libraries(ppuc-pinmame LINK_PUBLIC
         ppuc
         dmdutil
         sdldmd
         cargs
         SDL3
         SDL3_image
         yaml-cpp
         ${PPUC_LUA_LIBRARY}
         ws2_32
      )
   endif()

   if(PPUC_ENABLE_ESPEAK_NG)
      target_link_libraries(ppuc-pinmame LINK_PUBLIC
         ${PPUC_ESPEAK_NG_LIBRARY}
      )
   endif()
   if(PPUC_ENABLE_SDL3_MIXER)
      target_link_libraries(ppuc-pinmame LINK_PUBLIC
         ${PPUC_SDL3_MIXER_LINK_NAME}
      )
   endif()
else()
   target_link_directories(ppuc-pinmame PUBLIC
      third-party/build-libs/${PLATFORM}-${ARCH}
      third-party/runtime-libs/${PLATFORM}-${ARCH}
   )

   if(PPUC_USE_KMSDMD)
      target_link_libraries(ppuc-pinmame LINK_PUBLIC
         ppuc
         dmdutil
         kmsdmd
         cargs
         SDL3
         SDL3_image
         ${PPUC_YAML_CPP_LINK_LIBRARY}
         ${PPUC_LUA_LIBRARY}
      )
   else()
      target_link_libraries(ppuc-pinmame LINK_PUBLIC
         ppuc
         dmdutil
         sdldmd
         cargs
         SDL3
         SDL3_image
         ${PPUC_YAML_CPP_LINK_LIBRARY}
         ${PPUC_LUA_LIBRARY}
      )
   endif()

   if(PPUC_ENABLE_FLITE)
      target_link_libraries(ppuc-pinmame LINK_PUBLIC
         flite_cmu_us_kal
         flite_cmulex
         flite_usenglish
         flite
      )

      if(PLATFORM STREQUAL "linux")
         target_link_libraries(ppuc-pinmame LINK_PUBLIC
            asound
         )
      endif()
   endif()

   if(PPUC_ENABLE_ESPEAK_NG)
      target_link_libraries(ppuc-pinmame LINK_PUBLIC
         ${PPUC_ESPEAK_NG_LIBRARY}
      )
   endif()
   if(PPUC_ENABLE_SDL3_MIXER)
      target_link_libraries(ppuc-pinmame LINK_PUBLIC
         ${PPUC_SDL3_MIXER_LINK_NAME}
      )
   endif()
endif()

if(PPUC_BUILD_MENU)
add_executable(ppuc-menu
   src/AudioLanes.cpp
   src/AudioMixer.cpp
   src/AudioOutput.cpp
   src/GamePackage.cpp
   src/TableFolder.cpp
   src/menu.cpp
   src/MenuConfigYaml.cpp
   src/MenuGames.cpp
   src/SpeechCliSupport.cpp
   src/SpeechService.cpp
)
target_link_libraries(ppuc-menu PRIVATE ppuc_miniz)

target_include_directories(ppuc-menu PUBLIC
   ${PPUC_INCLUDE_DIRS}
)

target_compile_definitions(ppuc-menu PRIVATE
   PPUC_RUNTIME_LIB_SUBDIR="${PLATFORM}-${ARCH}"
)
if(PPUC_ENABLE_SDL3_MIXER)
   target_compile_definitions(ppuc-menu PRIVATE PPUC_HAS_SDL3_MIXER)
endif()
# The same fonts as the tools menu and the firmware screen. Without SDL_ttf the
# menu falls back to SDL's debug font rather than showing no text.
if(PPUC_HAVE_SDL3_TTF)
   target_compile_definitions(ppuc-menu PRIVATE PPUC_HAS_SDL3_TTF)
   target_link_libraries(ppuc-menu LINK_PUBLIC SDL3_ttf)
endif()

if(PPUC_ENABLE_FLITE)
   target_compile_definitions(ppuc-menu PRIVATE PPUC_HAS_FLITE)
   target_sources(ppuc-menu PRIVATE
      src/FliteSpeechService.cpp
   )
endif()

if(PPUC_ENABLE_ESPEAK_NG)
   target_compile_definitions(ppuc-menu PRIVATE PPUC_HAS_ESPEAK_NG)
   target_sources(ppuc-menu PRIVATE
      src/ESpeakNgSpeechService.cpp
   )
endif()

if(PLATFORM STREQUAL "win" OR PLATFORM STREQUAL "win-mingw")
   target_link_directories(ppuc-menu PUBLIC
      third-party/build-libs/${PLATFORM}-${ARCH}
      third-party/runtime-libs/${PLATFORM}-${ARCH}
   )
   if(ARCH STREQUAL "x64")
      target_link_libraries(ppuc-menu LINK_PUBLIC
         ppuc64
         cargs64
         SDL364
         SDL3_image64
         yaml-cpp
      )
   else()
      target_link_libraries(ppuc-menu LINK_PUBLIC
         ppuc
         cargs
         SDL3
         SDL3_image
         yaml-cpp
      )
   endif()

   if(PPUC_ENABLE_ESPEAK_NG)
      target_link_libraries(ppuc-menu LINK_PUBLIC
         ${PPUC_ESPEAK_NG_LIBRARY}
      )
   endif()
   if(PPUC_ENABLE_SDL3_MIXER)
      target_link_libraries(ppuc-menu LINK_PUBLIC
         ${PPUC_SDL3_MIXER_LINK_NAME}
      )
   endif()
else()
   target_link_directories(ppuc-menu PUBLIC
      third-party/build-libs/${PLATFORM}-${ARCH}
      third-party/runtime-libs/${PLATFORM}-${ARCH}
   )

   target_link_libraries(ppuc-menu LINK_PUBLIC
      ppuc
      cargs
      SDL3
      SDL3_image
      ${PPUC_YAML_CPP_LINK_LIBRARY}
   )

   if(PPUC_ENABLE_FLITE)
      target_link_libraries(ppuc-menu LINK_PUBLIC
         flite_cmu_us_kal
         flite_cmulex
         flite_usenglish
         flite
      )

      if(PLATFORM STREQUAL "linux")
         target_link_libraries(ppuc-menu LINK_PUBLIC
            asound
         )
      endif()
   endif()

   if(PPUC_ENABLE_ESPEAK_NG)
      target_link_libraries(ppuc-menu LINK_PUBLIC
         ${PPUC_ESPEAK_NG_LIBRARY}
      )
   endif()
   if(PPUC_ENABLE_SDL3_MIXER)
      target_link_libraries(ppuc-menu LINK_PUBLIC
         ${PPUC_SDL3_MIXER_LINK_NAME}
      )
   endif()
endif()
endif()

# Draws a game's scoreboard.yaml into a PNG with made-up scores, for whoever
# makes the art and for checking a layout without a machine. Needs SDL_ttf,
# like the scoreboard itself.
if(PPUC_HAVE_SDL3_TTF AND NOT (PLATFORM STREQUAL "win" OR PLATFORM STREQUAL "win-mingw"))
   add_executable(ppuc-scoreboard-preview
      src/scoreboard/BurnEffect.cpp
      src/scoreboard/Scoreboard.cpp
      src/scoreboard/ScoreboardModel.cpp
      src/scoreboard/ScoreboardYaml.cpp
      src/scoreboard/ScoreboardPreview.cpp
      src/tools/ServiceNotice.cpp
      src/tools/ToolsCanvas.cpp
   )
   target_include_directories(ppuc-scoreboard-preview PUBLIC ${PPUC_INCLUDE_DIRS})
   target_compile_definitions(ppuc-scoreboard-preview PRIVATE PPUC_HAS_SDL3_TTF)
   target_link_directories(ppuc-scoreboard-preview PUBLIC
      third-party/build-libs/${PLATFORM}-${ARCH}
      third-party/runtime-libs/${PLATFORM}-${ARCH}
   )
   target_link_libraries(ppuc-scoreboard-preview LINK_PUBLIC
      SDL3
      SDL3_image
      SDL3_ttf
      ${PPUC_YAML_CPP_LINK_LIBRARY}
   )
endif()

# Whether the backbox screen carries a video mode (docs/VIDEO_MODES.md, phase
# 0): moving sprites in stages over a game's scoreboard, with the renderer the
# machine uses, and how steadily the frames come.
if(PPUC_HAVE_SDL3_TTF AND NOT (PLATFORM STREQUAL "win" OR PLATFORM STREQUAL "win-mingw"))
   add_executable(ppuc-video-bench
      src/scoreboard/BurnEffect.cpp
      src/scoreboard/Scoreboard.cpp
      src/scoreboard/ScoreboardModel.cpp
      src/scoreboard/ScoreboardYaml.cpp
      src/tools/VideoBench.cpp
   )
   target_include_directories(ppuc-video-bench PUBLIC ${PPUC_INCLUDE_DIRS} src)
   target_compile_definitions(ppuc-video-bench PRIVATE PPUC_HAS_SDL3_TTF)
   target_link_directories(ppuc-video-bench PUBLIC
      third-party/build-libs/${PLATFORM}-${ARCH}
      third-party/runtime-libs/${PLATFORM}-${ARCH}
   )
   target_link_libraries(ppuc-video-bench LINK_PUBLIC
      SDL3
      SDL3_image
      SDL3_ttf
      ${PPUC_YAML_CPP_LINK_LIBRARY}
   )
endif()

# A game's video modes played on the desktop with the keyboard, its kit and
# rules loaded as ppuc loads them, on its scoreboard (docs/VIDEO_MODES.md,
# "Tools"); config-tool-qt starts it from a variant's Scoreboard page.
if(PPUC_HAVE_SDL3_TTF AND NOT (PLATFORM STREQUAL "win" OR PLATFORM STREQUAL "win-mingw"))
   add_executable(ppuc-video-play
      src/Adjustments.cpp
      src/LuaGameApi.cpp
      src/LuaRulesEngine.cpp
      src/LuaVideoApi.cpp
      src/MachineState.cpp
      src/SwitchReport.cpp
      src/dmd/DmdCanvas.cpp
      src/game/GameCore.cpp
      src/runtime/RulesScripts.cpp
      src/scoreboard/BurnEffect.cpp
      src/scoreboard/Scoreboard.cpp
      src/scoreboard/ScoreboardModel.cpp
      src/scoreboard/ScoreboardYaml.cpp
      src/tools/VideoPlay.cpp
      ${PPUC_LUA_SOURCES}
   )
   target_include_directories(ppuc-video-play PUBLIC ${PPUC_INCLUDE_DIRS} src)
   target_compile_definitions(ppuc-video-play PRIVATE PPUC_HAS_SDL3_TTF)
   target_link_directories(ppuc-video-play PUBLIC
      third-party/build-libs/${PLATFORM}-${ARCH}
      third-party/runtime-libs/${PLATFORM}-${ARCH}
   )
   target_link_libraries(ppuc-video-play LINK_PUBLIC
      SDL3
      SDL3_image
      SDL3_ttf
      ${PPUC_YAML_CPP_LINK_LIBRARY}
   )
   # Lua compiled in (PPUC_LUA_SOURCES) or, where the platform brings its own, linked.
   if(PPUC_LUA_LIBRARY)
      target_link_libraries(ppuc-video-play LINK_PUBLIC ${PPUC_LUA_LIBRARY})
   endif()
   if(PPUC_HAS_SDL3_MIXER_HEADERS AND PPUC_HAS_SDL3_MIXER_LIBS)
      target_compile_definitions(ppuc-video-play PRIVATE PPUC_HAS_SDL3_MIXER)
      target_link_libraries(ppuc-video-play LINK_PUBLIC ${PPUC_SDL3_MIXER_LINK_NAME})
   endif()
endif()

if(PPUC_BUILD_BACKBOX)
add_executable(ppuc-backbox
   src/backbox.cpp
)

target_include_directories(ppuc-backbox PUBLIC
   ${PPUC_INCLUDE_DIRS}
)

if(PLATFORM STREQUAL "win" OR PLATFORM STREQUAL "win-mingw")
   target_link_directories(ppuc-backbox PUBLIC
      third-party/build-libs/${PLATFORM}-${ARCH}
      third-party/runtime-libs/${PLATFORM}-${ARCH}
   )
   if(ARCH STREQUAL "x64")
      target_link_libraries(ppuc-backbox LINK_PUBLIC
         dmdutil64
         sdldmd64
         cargs64
         SDL364
         SDL3_image64
         sockpp64
         ws2_32
      )
   else()
      target_link_libraries(ppuc-backbox LINK_PUBLIC
         dmdutil
         sdldmd
         cargs
         SDL3
         SDL3_image
         sockpp
         ws2_32
      )
   endif()
else()
   target_link_directories(ppuc-backbox PUBLIC
      third-party/runtime-libs/${PLATFORM}-${ARCH}
   )

   target_link_libraries(ppuc-backbox LINK_PUBLIC
      dmdutil
      sdldmd
      cargs
      SDL3
      SDL3_image
      sockpp
   )
endif()
endif()

# ppuc-bus: the boards on the bus without a game (scan, firmware update,
# bench), for a person at the machine and for the config tool. libppuc and
# yaml-cpp only; docs/PPUC_BUS.md.
add_executable(ppuc-bus
   src/bus/BusTool.cpp
   src/FirmwarePolicy.cpp
   src/Uf2Image.cpp
)
target_include_directories(ppuc-bus PUBLIC ${PPUC_INCLUDE_DIRS} src)
if(PLATFORM STREQUAL "win" OR PLATFORM STREQUAL "win-mingw")
   target_link_directories(ppuc-bus PUBLIC
      third-party/build-libs/${PLATFORM}-${ARCH}
      third-party/runtime-libs/${PLATFORM}-${ARCH}
   )
   if(ARCH STREQUAL "x64")
      target_link_libraries(ppuc-bus LINK_PUBLIC ppuc64 yaml-cpp ws2_32)
   else()
      target_link_libraries(ppuc-bus LINK_PUBLIC ppuc yaml-cpp ws2_32)
   endif()
else()
   target_link_directories(ppuc-bus PUBLIC
      third-party/build-libs/${PLATFORM}-${ARCH}
      third-party/runtime-libs/${PLATFORM}-${ARCH}
   )
   target_link_libraries(ppuc-bus LINK_PUBLIC ppuc ${PPUC_YAML_CPP_LINK_LIBRARY} pthread)
endif()

endif() # NOT PPUC_ONLY_VPX_PLUGIN: the executables

# The PPUC plugin for Visual Pinball X: a ROM-less game (GameCore and its Lua
# rules) behind the script class PPUC.Controller. See docs/VPX_PLUGIN.md.
option(PPUC_BUILD_VPX_PLUGIN "Build the PPUC plugin for Visual Pinball X" ON)
if(PPUC_BUILD_VPX_PLUGIN)
   set(PPUC_GAME_RUNTIME_SOURCES
      src/Adjustments.cpp
      src/MachineState.cpp
      src/SwitchReport.cpp
      src/LuaGameApi.cpp
      src/LuaRulesEngine.cpp
      src/LuaVideoApi.cpp
      src/ScriptEngine.cpp
      src/scoreboard/ScoreboardModel.cpp
      src/dmd/DmdCanvas.cpp
      src/dmd/DmdDefaultScreen.cpp
      src/tools/ServiceNotice.cpp
      src/dmd/DmdRenderer.cpp
      src/game/GameConfigYaml.cpp
      src/game/GameCore.cpp
      src/game/PlayfieldAssist.cpp
      src/runtime/GameRulesBridge.cpp
      src/runtime/InterceptorOutputs.cpp
      src/runtime/MachineAdjustments.cpp
      src/runtime/MachineStore.cpp
      src/runtime/RulesScripts.cpp
      src/runtime/ScoreboardFacts.cpp
      src/runtime/ScriptGameRuntime.cpp
      src/scoreboard/ScoreboardYaml.cpp
   )
   # VPX's web build loads no libraries at run time: there every plugin is a
   # static library linked into VPX (VPX_EXTRA_STATIC_PLUGINS, set by
   # platforms/wasm/wasm64/vpinball-ppuc.cmake).
   set(PPUC_VPX_PLUGIN_LIBRARY_TYPE MODULE)
   if(PLATFORM STREQUAL "wasm")
      set(PPUC_VPX_PLUGIN_LIBRARY_TYPE STATIC)
   endif()
   add_library(PpucVpxPlugin ${PPUC_VPX_PLUGIN_LIBRARY_TYPE}
      ${PPUC_GAME_RUNTIME_SOURCES}
      ${PPUC_LUA_SOURCES}
      src/AltSoundCommand.cpp
      src/CoinDoor.cpp
      src/ScriptObject.cpp
      src/tools/AdjustmentsTool.cpp
      src/vpxplugin/SideLoad.cpp
      src/vpxplugin/VpxGameController.cpp
      src/vpxplugin/VpxMechs.cpp
      src/vpxplugin/VpxServiceTools.cpp
      src/vpxplugin/PpucPlugin.cpp
   )
   target_include_directories(PpucVpxPlugin PRIVATE ${PPUC_INCLUDE_DIRS})
   target_link_directories(PpucVpxPlugin PRIVATE
      third-party/build-libs/${PLATFORM}-${ARCH}
      third-party/runtime-libs/${PLATFORM}-${ARCH}
   )
   if(PPUC_LUA_LIBRARY)
      target_link_libraries(PpucVpxPlugin PRIVATE ${PPUC_LUA_LIBRARY})
   endif()
   target_link_libraries(PpucVpxPlugin PRIVATE ${PPUC_YAML_CPP_LINK_LIBRARY})
   if(PPUC_ONLY_VPX_PLUGIN AND (MSVC OR PLATFORM STREQUAL "wasm"))
      # platforms/vpx-plugin.sh links yaml-cpp in statically: VPX has none.
      target_compile_definitions(PpucVpxPlugin PRIVATE YAML_CPP_STATIC_DEFINE)
   endif()
   # The scoreboard on VPX's Backglass window, drawn with SDL3, SDL3_image and
   # SDL3_ttf. Those are VPX's own: the plugin is linked against the staged
   # headers and libraries, but finds the ones in VPX at run time (rpath below)
   # and so shares them with VPX and its plugins, PUP among them. SDL3_image
   # goes beside the plugin on Linux and Windows, where VPX has it only in its
   # plugins' folders (below).
   # On Windows only the MSVC plugin (platforms/vpx-plugin.sh), which links to
   # VPX's DLLs by their names there through import libraries made from SDL's
   # export lists; Windows finds them in VPX's folder.
   set(PPUC_VPX_SDL_LIBRARIES SDL3 SDL3_image SDL3_ttf)
   set(PPUC_VPX_SCOREBOARD_PLATFORM ON)
   if(PLATFORM STREQUAL "wasm")
      # The static library records no libraries: VPX's executable links its
      # own SDL3, SDL3_image and SDL3_ttf, and the plugin's symbols resolve to
      # those.
      set(PPUC_VPX_SDL_LIBRARIES "")
   elseif(PLATFORM STREQUAL "win" AND PPUC_ONLY_VPX_PLUGIN)
      if(ARCH STREQUAL "x64")
         set(PPUC_VPX_SDL_LIBRARIES SDL364 SDL3_image64 SDL3_ttf64)
      endif()
   elseif(PLATFORM STREQUAL "win" OR PLATFORM STREQUAL "win-mingw")
      set(PPUC_VPX_SCOREBOARD_PLATFORM OFF)
   endif()
   if(PPUC_HAVE_SDL3_TTF AND PPUC_VPX_SCOREBOARD_PLATFORM)
      target_sources(PpucVpxPlugin PRIVATE
         src/scoreboard/BurnEffect.cpp
         src/scoreboard/Scoreboard.cpp
         src/tools/ToolsCanvas.cpp
         src/vpxplugin/ScoreboardPainter.cpp
      )
      target_compile_definitions(PpucVpxPlugin PRIVATE PPUC_HAS_SDL3_TTF PPUC_VPX_SCOREBOARD)
      target_link_libraries(PpucVpxPlugin PRIVATE ${PPUC_VPX_SDL_LIBRARIES})
      # ppuc.playSound's MP3 (a video mode's sounds): dr_mp3, the decoder in
      # SDL3_mixer's sources, which external.sh fetches for ppuc-pinmame.
      # Without it the plugin plays WAV only.
      find_path(PPUC_DR_MP3_INCLUDE_DIR NAMES dr_mp3.h
         PATHS "${CMAKE_CURRENT_SOURCE_DIR}/external/SDL3_mixer/SDL_mixer/src/dr_libs" NO_DEFAULT_PATH
         NO_CMAKE_FIND_ROOT_PATH)
      if(PPUC_DR_MP3_INCLUDE_DIR)
         target_include_directories(PpucVpxPlugin PRIVATE "${PPUC_DR_MP3_INCLUDE_DIR}")
         target_compile_definitions(PpucVpxPlugin PRIVATE PPUC_HAS_DR_MP3)
      else()
         message(STATUS "plugin-ppuc: playSound plays WAV only (no dr_mp3.h in external/SDL3_mixer)")
      endif()
   else()
      message(STATUS "plugin-ppuc: no scoreboard (needs SDL3_ttf)")
   endif()
   set(PPUC_VPX_PLUGIN_OUTPUT_NAME "plugin-ppuc")
   # plugin.cfg names plugin-ppuc64.dll for windows.x64, MinGW builds included.
   if((PLATFORM STREQUAL "win" OR PLATFORM STREQUAL "win-mingw") AND ARCH STREQUAL "x64")
      set(PPUC_VPX_PLUGIN_OUTPUT_NAME "plugin-ppuc64")
   endif()
   set_target_properties(PpucVpxPlugin PROPERTIES
      OUTPUT_NAME "${PPUC_VPX_PLUGIN_OUTPUT_NAME}"
      PREFIX ""
      BUILD_WITH_INSTALL_RPATH TRUE
   )
   if(PLATFORM STREQUAL "macos")
      # A MODULE library is a .so on macOS; plugin.cfg names .dylib, as every
      # other plugin does. yaml-cpp sits beside it; SDL is VPX's: in the app
      # bundle's Frameworks, seen from Contents/PlugIns/ppuc as VPX's own
      # plugins see it, or from the executable for a plugin in a plugins
      # folder of its own (VPX's -PrefPath).
      set_target_properties(PpucVpxPlugin PROPERTIES SUFFIX ".dylib"
         INSTALL_RPATH "@loader_path;@loader_path/../../Frameworks;@executable_path/../Frameworks;@executable_path")
   elseif(NOT PLATFORM STREQUAL "win" AND NOT PLATFORM STREQUAL "win-mingw")
      # VPX keeps its libraries beside the executable, the plugins in
      # plugins/<name>/ below it.
      set_target_properties(PpucVpxPlugin PROPERTIES INSTALL_RPATH "$ORIGIN;$ORIGIN/../..")
   endif()
   set(PPUC_VPX_PLUGIN_DIR "${CMAKE_BINARY_DIR}/plugins/ppuc")
   # The plugin's version is ppuc's (src/ppuc_version.h), so VPX's plugin list
   # names the release a plugin came from.
   configure_file(src/vpxplugin/plugin.cfg.in "${CMAKE_BINARY_DIR}/vpxplugin/plugin.cfg" @ONLY)
   add_custom_command(TARGET PpucVpxPlugin POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E make_directory "${PPUC_VPX_PLUGIN_DIR}"
      COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_BINARY_DIR}/vpxplugin/plugin.cfg" "${PPUC_VPX_PLUGIN_DIR}/plugin.cfg"
      COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:PpucVpxPlugin>" "${PPUC_VPX_PLUGIN_DIR}"
      # PPUC's game kit beside the plugin (lua/kit), for script games
      COMMAND "${CMAKE_COMMAND}" -E rm -rf "${PPUC_VPX_PLUGIN_DIR}/lua"
      COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/lua/kit" "${PPUC_VPX_PLUGIN_DIR}/lua/kit"
   )
   # The plugin finds yaml-cpp beside itself (@loader_path / $ORIGIN), in the
   # build tree as in a VPX plugins folder.
   file(GLOB PPUC_YAML_CPP_RUNTIME_LIBS "${PPUC_STAGED_RUNTIME_LIB_DIR}/*yaml-cpp*")
   if(PLATFORM STREQUAL "wasm")
      # VPX links yaml-cpp's static library with the plugin's.
      set(PPUC_YAML_CPP_RUNTIME_LIBS "${PPUC_YAML_CPP_LINK_LIBRARY}")
   endif()
   foreach(PPUC_YAML_CPP_RUNTIME_LIB IN LISTS PPUC_YAML_CPP_RUNTIME_LIBS)
      add_custom_command(TARGET PpucVpxPlugin POST_BUILD
         COMMAND "${CMAKE_COMMAND}" -E copy "${PPUC_YAML_CPP_RUNTIME_LIB}" "${PPUC_VPX_PLUGIN_DIR}"
      )
   endforeach()
   # SDL3_image beside the plugin where VPX does not have it in its own folder.
   # VPX keeps SDL3 and SDL3_ttf beside its executable on Linux and Windows, but
   # SDL3_image only in the folders of the plugins that use it (plugins/pup,
   # plugins/flexdmd), as each of those ships its own copy; macOS's app bundle
   # has it in Contents/Frameworks, where the rpath above finds it. The loader
   # shares one copy by its name (soname, DLL name) with any other plugin.
   # Linux: ppuc's own build of it (external.sh), against VPX's SDL3; Windows:
   # VPX's revision, built by platforms/vpx-plugin.sh with VPX's DLL names.
   if(PPUC_HAVE_SDL3_TTF AND PPUC_VPX_SCOREBOARD_PLATFORM AND
      (PLATFORM STREQUAL "linux" OR (PLATFORM STREQUAL "win" AND PPUC_ONLY_VPX_PLUGIN)))
      if(PLATFORM STREQUAL "linux")
         file(GLOB PPUC_SDL3_IMAGE_RUNTIME_LIBS "${PPUC_STAGED_RUNTIME_LIB_DIR}/libSDL3_image.so*")
      else()
         file(GLOB PPUC_SDL3_IMAGE_RUNTIME_LIBS "${PPUC_STAGED_RUNTIME_LIB_DIR}/SDL3_image*.dll")
      endif()
      if(NOT PPUC_SDL3_IMAGE_RUNTIME_LIBS)
         message(FATAL_ERROR "plugin-ppuc: no SDL3_image in ${PPUC_STAGED_RUNTIME_LIB_DIR} to ship beside the plugin")
      endif()
      foreach(PPUC_SDL3_IMAGE_RUNTIME_LIB IN LISTS PPUC_SDL3_IMAGE_RUNTIME_LIBS)
         # cp -a on Linux: libSDL3_image.so and .so.0 are links to the library.
         if(PLATFORM STREQUAL "linux")
            add_custom_command(TARGET PpucVpxPlugin POST_BUILD
               COMMAND cp -a "${PPUC_SDL3_IMAGE_RUNTIME_LIB}" "${PPUC_VPX_PLUGIN_DIR}/"
            )
         else()
            add_custom_command(TARGET PpucVpxPlugin POST_BUILD
               COMMAND "${CMAKE_COMMAND}" -E copy "${PPUC_SDL3_IMAGE_RUNTIME_LIB}" "${PPUC_VPX_PLUGIN_DIR}"
            )
         endif()
      endforeach()
   endif()
endif()

# A plugin that observes the bus and logs what it sees. Built with the tests
# because that is what it is for: every claim about PPUC's ControllerDef, its
# sound commands and its injected state events is otherwise only inferred from
# reading other plugins' source.
if(PPUC_BUILD_TESTS)
   add_library(FakeCtlPlugin MODULE tests/fakectl/FakeCtlPlugin.cpp)
   target_include_directories(FakeCtlPlugin PRIVATE ${PPUC_INCLUDE_DIRS})
   set_target_properties(FakeCtlPlugin PROPERTIES
      OUTPUT_NAME "plugin-fakectl"
      PREFIX ""
   )
   if(PLATFORM STREQUAL "macos")
      # CMake gives a MODULE library .so on macOS; plugin.cfg names .dylib, as
      # every other plugin in the folder does.
      set_target_properties(FakeCtlPlugin PROPERTIES SUFFIX ".dylib")
   endif()

   # Drives the host halves without hardware and asserts on what FakeCtl saw.
   # Separate from ppuc_tests on purpose: that target must keep linking without
   # SDL, and this one needs the real MediaPluginHost.
   add_executable(ppuc_plugin_smoke
      src/AudioLanes.cpp
      src/AudioMixer.cpp
      src/AudioOutput.cpp
      src/AltSoundCommand.cpp
      src/MediaPluginHost.cpp
      src/PluginDir.cpp
      src/DmdSampler.cpp
      src/DmdSourceProvider.cpp
      src/DmdSourceSelect.cpp
      src/ScriptObject.cpp
      tests/fakectl/plugin_smoke.cpp
   )
   target_include_directories(ppuc_plugin_smoke PRIVATE ${PPUC_INCLUDE_DIRS})
   target_link_directories(ppuc_plugin_smoke PRIVATE
      third-party/build-libs/${PLATFORM}-${ARCH}
      third-party/runtime-libs/${PLATFORM}-${ARCH}
   )
   target_link_libraries(ppuc_plugin_smoke PRIVATE SDL3 SDL3_image ${PPUC_VPXHOST_TARGET})
   set_target_properties(ppuc_plugin_smoke PROPERTIES
      BUILD_WITH_INSTALL_RPATH TRUE
      INSTALL_RPATH "${CMAKE_CURRENT_SOURCE_DIR}/third-party/runtime-libs/${PLATFORM}-${ARCH}"
   )
   add_test(NAME ppuc_plugin_smoke
      COMMAND ppuc_plugin_smoke "${CMAKE_BINARY_DIR}/plugins")

   # Loads plugin-ppuc through the plugin bus and drives PPUC.Controller by
   # name, the way a VPX table script does.
   if(PPUC_BUILD_VPX_PLUGIN)
      add_executable(ppuc_vpx_plugin_smoke
         src/ScriptObject.cpp
         tests/vpxplugin/vpx_plugin_smoke.cpp
      )
      target_include_directories(ppuc_vpx_plugin_smoke PRIVATE ${PPUC_INCLUDE_DIRS})
      target_link_libraries(ppuc_vpx_plugin_smoke PRIVATE vpxhost::vpxhost)
      # The plugin draws its scoreboard with VPX's SDL, which it finds through
      # the executable's rpath; here that is the staged SDL.
      set_target_properties(ppuc_vpx_plugin_smoke PROPERTIES
         BUILD_WITH_INSTALL_RPATH TRUE
         INSTALL_RPATH "${CMAKE_CURRENT_SOURCE_DIR}/third-party/runtime-libs/${PLATFORM}-${ARCH}"
      )
      add_dependencies(ppuc_vpx_plugin_smoke PpucVpxPlugin)
      add_test(NAME ppuc_vpx_plugin_smoke
         COMMAND ppuc_vpx_plugin_smoke "${CMAKE_BINARY_DIR}/plugins")
      if(PLATFORM STREQUAL "linux")
         # dlopen resolves the plugin's own dependencies (VPX's SDL) only
         # through the plugin's RUNPATH, $ORIGIN and $ORIGIN/../.. as in VPX's
         # folder, never through this executable's. In the build tree SDL is in
         # the staged runtime libraries.
         set_tests_properties(ppuc_vpx_plugin_smoke PROPERTIES
            ENVIRONMENT "LD_LIBRARY_PATH=${CMAKE_CURRENT_SOURCE_DIR}/third-party/runtime-libs/${PLATFORM}-${ARCH}")
      endif()
   endif()
   set(PPUC_FAKECTL_DIR "${CMAKE_BINARY_DIR}/plugins/fakectl")
   add_custom_command(TARGET FakeCtlPlugin POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E make_directory "${PPUC_FAKECTL_DIR}"
      COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_CURRENT_SOURCE_DIR}/tests/fakectl/plugin.cfg" "${PPUC_FAKECTL_DIR}/plugin.cfg"
      COMMAND "${CMAKE_COMMAND}" -E copy "$<TARGET_FILE:FakeCtlPlugin>" "${PPUC_FAKECTL_DIR}"
   )
endif()

if(PPUC_BUILD_TESTS)
   enable_testing()

   # LuaRulesEngine is the most valuable unit to cover: it is the newest
   # subsystem, it owns game behaviour, and it is cleanly injectable — all of
   # its outputs go through std::function callbacks and it has no dependency on
   # PPUC or the serial transport.
   #
   # Every source listed here must link without libppuc, libpinmame, yaml-cpp,
   # SDL or DMDUtil. That constraint is what keeps the tests fast and buildable
   # anywhere; when a unit needs one of those, split the dependency-free logic
   # into its own translation unit rather than linking it here. PinmameNvram-
   # Tracking.cpp is the worked example: the decoder takes an injected byte
   # reader, while map loading lives in PinmameNvramMapLoader.cpp and is not
   # part of this target.
   add_executable(ppuc_tests
      src/Adjustments.cpp
      src/scoreboard/BurnEffect.cpp
      src/scoreboard/ScoreboardModel.cpp
      src/CoinDoor.cpp
      src/CpuLedBridge.cpp
      src/MachineState.cpp
      src/SwitchReport.cpp
      src/RomSpeedTracker.cpp
      src/HealthLog.cpp
      src/AttractSlides.cpp
      src/BallTroughWatch.cpp
      src/SwitchHold.cpp
      src/LedStringWalk.cpp
      src/LedStringWalkYaml.cpp
      src/PlayfieldMap.cpp
      src/GamePackage.cpp
      src/TableFolder.cpp
      src/MenuGames.cpp
      src/AudioLanes.cpp
      src/AudioMixer.cpp
      src/LuaGameApi.cpp
      src/LuaRulesEngine.cpp
      src/LuaVideoApi.cpp
      src/AltSoundCommand.cpp
      src/PinmameNvramTracking.cpp
      src/DmdSourceSelect.cpp
      src/ScriptObject.cpp
      src/SegmentDigitDecode.cpp
      src/Uf2Image.cpp
      src/FirmwarePolicy.cpp
      src/ScriptEngine.cpp
      src/dmd/DmdCanvas.cpp
      src/dmd/DmdDefaultScreen.cpp
      src/tools/ServiceNotice.cpp
      src/dmd/DmdRenderer.cpp
      src/game/BenchBalls.cpp
      src/game/GameConfigYaml.cpp
      src/game/GameCore.cpp
      src/game/PlayfieldAssist.cpp
      src/runtime/GameRulesBridge.cpp
      src/runtime/InterceptorOutputs.cpp
      src/runtime/MachineAdjustments.cpp
      src/runtime/MachineStore.cpp
      src/runtime/RulesScripts.cpp
      src/runtime/ScoreboardFacts.cpp
      src/runtime/ScriptGameRuntime.cpp
      src/scoreboard/ScoreboardYaml.cpp
      src/tools/AdjustmentsTool.cpp
      src/vpxplugin/SideLoad.cpp
      src/vpxplugin/VpxGameController.cpp
      src/vpxplugin/VpxMechs.cpp
      src/vpxplugin/VpxServiceTools.cpp
      ${PPUC_LUA_SOURCES}
      tests/main.cpp
      tests/GameFixture.h
      tests/RulesFixture.h
      tests/test_game_core.cpp
      tests/test_dmd_canvas.cpp
      tests/test_dmd_source_select.cpp
      tests/test_dmd_pacing.cpp
      tests/test_game_tilt.cpp
      tests/test_game_config_yaml.cpp
      tests/test_tool_sounds.cpp
      tests/test_service_tools.cpp
      tests/test_service_notice.cpp
      tests/test_board_flipper_gate.cpp
      tests/test_health_log.cpp
      tests/test_playfield_assist.cpp
      tests/test_lua_game_api.cpp
      tests/test_flash_multiball.cpp
      tests/test_lua_rules_engine.cpp
      tests/test_video_modes.cpp
      tests/test_video_library.cpp
      tests/test_altsound_command.cpp
      tests/test_thread_handoff.cpp
      tests/test_machine_state.cpp
      tests/test_lua_rules_timing.cpp
      tests/test_pinmame_nvram_tracking.cpp
      tests/test_attract_slides.cpp
      tests/test_ball_trough_watch.cpp
      tests/test_bench_balls.cpp
      tests/test_switch_hold.cpp
      tests/test_game_on_hold.cpp
      tests/test_made_game_on.cpp
      tests/test_gi_string.cpp
      tests/test_service_test_pause.cpp
      tests/test_led_string_walk.cpp
      tests/test_cpu_led_bridge.cpp
      tests/test_playfield_map.cpp
      tests/test_game_package.cpp
      tests/test_table_folder.cpp
      tests/test_obsolete_ini_keys.cpp
      tests/test_menu_games.cpp
      tests/test_audio_lanes.cpp
      tests/test_audio_mixer.cpp
      tests/test_plugin_switch_map.cpp
      tests/test_rom_speed_tracker.cpp
      tests/test_script_object.cpp
      tests/test_segment_digit_decode.cpp
      tests/test_board_type_check.cpp
      tests/test_uf2_image.cpp
      tests/test_firmware_policy.cpp
      tests/test_scoreboard.cpp
      tests/test_interceptor_outputs.cpp
      tests/test_game_rules_bridge.cpp
      tests/test_rules_scripts.cpp
      tests/test_machine_adjustments.cpp
      tests/test_script_game_runtime.cpp
      tests/test_vpx_game_controller.cpp
   )

   target_include_directories(ppuc_tests PRIVATE ${PPUC_INCLUDE_DIRS} tests)

   if(PLATFORM STREQUAL "win" OR PLATFORM STREQUAL "win-mingw")
      target_link_directories(ppuc_tests PRIVATE
         third-party/build-libs/${PLATFORM}-${ARCH}
         third-party/runtime-libs/${PLATFORM}-${ARCH}
      )
   else()
      target_link_directories(ppuc_tests PRIVATE
         third-party/build-libs/${PLATFORM}-${ARCH}
         third-party/runtime-libs/${PLATFORM}-${ARCH}
      )
   endif()

   if(PPUC_LUA_LIBRARY)
      target_link_libraries(ppuc_tests PRIVATE ${PPUC_LUA_LIBRARY})
   endif()
   # yaml-cpp, for the emGame config loader. Like ppuc_plugin_smoke, the test
   # runs from the build tree, so it finds the staged library there.
   target_link_libraries(ppuc_tests PRIVATE ${PPUC_YAML_CPP_LINK_LIBRARY})
   target_link_libraries(ppuc_tests PRIVATE ppuc_miniz)
   set_target_properties(ppuc_tests PROPERTIES
      BUILD_WITH_INSTALL_RPATH TRUE
      INSTALL_RPATH "${CMAKE_CURRENT_SOURCE_DIR}/third-party/runtime-libs/${PLATFORM}-${ARCH}"
   )

   add_test(NAME ppuc_tests COMMAND ppuc_tests)

   # Everything ctest runs from this build tree. CI builds this target: a test
   # whose binary was not built shows up as "Not Run" and fails the suite.
   add_custom_target(ppuc_test_binaries)
   add_dependencies(ppuc_test_binaries ppuc_tests ppuc_plugin_smoke FakeCtlPlugin)
   if(TARGET ppuc_vpx_plugin_smoke)
      add_dependencies(ppuc_test_binaries ppuc_vpx_plugin_smoke)
   endif()

   # PPUC's game kit (lua/kit): its own offline tests, in the simulator, with
   # a Lua built from the staged sources.
   if(NOT WIN32)
      add_test(NAME ppuc_lua_kit COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/lua/test.sh")
   endif()

   # The one test that runs a real ROM. It is the only check that a solenoid
   # edge produced by the emulator actually reaches a host sink -- the RT poll
   # thread and the quiesce gate have no other end-to-end coverage. It skips
   # itself (exit 77) when ppuc_games is not checked out beside this repo, so it
   # is safe to leave enabled everywhere.
   add_test(NAME ppuc_tmwrp_coldstart
      COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/tmwrp_coldstart.sh")
   # Deliberately not $<TARGET_FILE:ppuc-pinmame>: the build-tree binary has no
   # usable rpath and aborts on libppuc. Only the packaged tree under ppuc/ can
   # be run, which is what the script defaults to.
   set_tests_properties(ppuc_tmwrp_coldstart PROPERTIES
      SKIP_RETURN_CODE 77
      TIMEOUT 120)

   # An unknown ROM ends the run with status 1 instead of a crash on the way
   # out. Same packaged-binary rule as above; needs no ROM.
   add_test(NAME ppuc_unknown_rom
      COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/unknown_rom.sh")
   set_tests_properties(ppuc_unknown_rom PROPERTIES
      SKIP_RETURN_CODE 77
      TIMEOUT 60)

   # ppuc-pinmame with a ROM-less Lua game on io-boards' board simulator: every
   # board configured over the simulated bus, the attract mode on the LED
   # strings, a switch from a board reaching the game. Skips (77) without the
   # simulator (ppuc/sim, or PPUC_IO_SIM), without a libppuc that reaches it,
   # or without the game (Dirty Harry's Lua variant beside this repo, or
   # PPUC_SIM_GAME). Same packaged-binary rule as above.
   add_test(NAME ppuc_sim_smoke
      COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/sim_smoke.sh")
   set_tests_properties(ppuc_sim_smoke PROPERTIES
      SKIP_RETURN_CODE 77
      TIMEOUT 120)

   # ppuc-bus on the board simulator: scan, update plan and transfer, the
   # bench's coil limits (docs/PPUC_BUS.md). Skips (77) without the packaged
   # ppuc-bus or the simulator.
   add_test(NAME ppuc_bus_smoke
      COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/bus_smoke.sh")
   set_tests_properties(ppuc_bus_smoke PROPERTIES
      SKIP_RETURN_CODE 77
      TIMEOUT 180)

   # ppuc-menu's first frame, rendered headless to a PNG and checked for size
   # and content. Same packaged-binary rule as above.
   add_test(NAME ppuc_menu_render
      COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/menu_render.sh")
   set_tests_properties(ppuc_menu_render PROPERTIES
      SKIP_RETURN_CODE 77
      TIMEOUT 60)
endif()
