# Links PPUC's plugin into VPX's web build.
#
# VPX's web build loads no libraries at run time: every plugin is a static
# library linked into its executable and registered by name in
# src/core/player.cpp. Plugins from outside VPX's tree are given to its
# configure in VPX_EXTRA_STATIC_PLUGINS, VPX_EXTRA_STATIC_PLUGIN_LIBS and
# VPX_EXTRA_STATIC_PLUGIN_LINK_OPTIONS. This file sets them for PPUC, as an
# initial cache script:
#
#   emcmake cmake -DPLATFORM=wasm -DARCH=wasm64 \
#      -C <this folder>/vpinball-ppuc.cmake ...
#
# The folder this file is in holds what platforms/vpx-plugin.sh wasm wasm64
# builds: plugin-ppuc.a, libyaml-cpp.a and the Lua game kit (lua/kit), which
# VPX preloads into its virtual file system where the plugin looks for it.
#
# Until VPX has these variables, vpinball-ppuc.patch beside this file adds
# them (make/CMakeLists_app.txt and src/core/player.cpp); without it VPX
# ignores them and builds without PPUC.

set(_ppuc_dir "${CMAKE_CURRENT_LIST_DIR}")
foreach(_ppuc_file plugin-ppuc.a libyaml-cpp.a lua/kit)
   if(NOT EXISTS "${_ppuc_dir}/${_ppuc_file}")
      message(FATAL_ERROR "PPUC's web plugin has no ${_ppuc_file} in ${_ppuc_dir}: run ppuc's platforms/vpx-plugin.sh wasm wasm64")
   endif()
endforeach()

# FORCE: a configure of an existing build folder takes this folder's values.
set(VPX_EXTRA_STATIC_PLUGINS "PPUC" CACHE STRING "" FORCE)
# SDL3, SDL3_image and SDL3_ttf, which the plugin uses, are VPX's.
set(VPX_EXTRA_STATIC_PLUGIN_LIBS
   "${_ppuc_dir}/plugin-ppuc.a;${_ppuc_dir}/libyaml-cpp.a" CACHE STRING "" FORCE)
set(VPX_EXTRA_STATIC_PLUGIN_LINK_OPTIONS
   "--preload-file=${_ppuc_dir}/lua/kit@/plugins/ppuc/lua/kit" CACHE STRING "" FORCE)
