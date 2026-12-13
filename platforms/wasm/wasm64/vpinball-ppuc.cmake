# Links VPX's PPUC plugin into VPX's web build.
#
# VPX's web build loads no libraries at run time: every plugin is a static
# library linked into its executable and registered by name in
# src/core/player.cpp. This file adds PPUC's to that link, without changing
# VPX's CMake files: give it to VPX's configure as
#
#   emcmake cmake -DPLATFORM=wasm -DARCH=wasm64 \
#      -DCMAKE_PROJECT_vpinball_INCLUDE=<this folder>/vpinball-ppuc.cmake ...
#
# and apply vpinball-ppuc.patch, the registration, to VPX's sources. The folder
# this file is in holds what platforms/vpx-plugin.sh wasm wasm64 builds:
# plugin-ppuc.a, libyaml-cpp.a and the Lua game kit (lua/kit), which VPX
# preloads into its virtual file system where the plugin looks for it.
# PPUC_WASM_PLUGIN_DIR names another folder.

if(NOT PLATFORM STREQUAL "wasm")
   message(FATAL_ERROR "vpinball-ppuc.cmake is for VPX's web build (PLATFORM wasm), not ${PLATFORM}")
endif()

if(NOT DEFINED PPUC_WASM_PLUGIN_DIR OR PPUC_WASM_PLUGIN_DIR STREQUAL "")
   set(PPUC_WASM_PLUGIN_DIR "${CMAKE_CURRENT_LIST_DIR}")
endif()
foreach(_ppuc_file plugin-ppuc.a libyaml-cpp.a lua/kit)
   if(NOT EXISTS "${PPUC_WASM_PLUGIN_DIR}/${_ppuc_file}")
      message(FATAL_ERROR "PPUC's web plugin has no ${_ppuc_file} in ${PPUC_WASM_PLUGIN_DIR}: run ppuc's platforms/vpx-plugin.sh wasm wasm64")
   endif()
endforeach()
message(STATUS "PPUC plugin: ${PPUC_WASM_PLUGIN_DIR}")

# The vpinball target exists only once VPX's CMakeLists.txt has run: deferred
# to its end.
function(ppuc_link_into_vpinball)
   if(NOT TARGET vpinball)
      message(FATAL_ERROR "vpinball-ppuc.cmake: VPX defined no vpinball target (BUILD_APP OFF?)")
   endif()
   # Registers PPUC beside VPX's own plugins (vpinball-ppuc.patch).
   target_compile_definitions(vpinball PRIVATE VPX_STATIC_PLUGIN_PPUC)
   # SDL3, SDL3_image and SDL3_ttf, which the plugin uses, are VPX's.
   target_link_libraries(vpinball PUBLIC
      "${PPUC_WASM_PLUGIN_DIR}/plugin-ppuc.a"
      "${PPUC_WASM_PLUGIN_DIR}/libyaml-cpp.a"
   )
   target_link_options(vpinball PUBLIC
      "--preload-file=${PPUC_WASM_PLUGIN_DIR}/lua/kit@/plugins/ppuc/lua/kit"
   )
   set_property(TARGET vpinball APPEND PROPERTY LINK_DEPENDS
      "${PPUC_WASM_PLUGIN_DIR}/plugin-ppuc.a"
      "${PPUC_WASM_PLUGIN_DIR}/libyaml-cpp.a"
   )
endfunction()
cmake_language(DEFER CALL ppuc_link_into_vpinball)
