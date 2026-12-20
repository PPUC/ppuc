# Third party libraries


## ini-cpp

- Upstream: https://github.com/SSARCandy/ini-cpp
- License: New BSD license

## cargs

- Upstream: https://github.com/likle/cargs
- License: MIT License

## sockpp

- Upstream: https://github.com/fpagliughi/sockpp
- License: BSD 3-Clause License

## libzedmd

- Upstream: https://github.com/PPUC/libzedmd
- License: GPL-3.0 license

## libserum

- Upstream: https://github.com/PPUC/libserum
- Original: https://github.com/zesinger/libserum
- License: GPL-2.0-or-later

## libpupdmd

- Upstream: https://github.com/ppuc/libpupdmd
- License: GPL-3.0 license

## libframeutil

- Upstream: https://github.com/PPUC/libframeutil
- License: GPL-3.0 license
## libvni

- Upstream: https://github.com/PPUC/libvni
- License: GPL-2.0 license

## libdmdutil

- Upstream: https://github.com/vpinball/libdmdutil
- License: GPL-3.0-or-later

## libsdldmd

- Upstream: https://github.com/PPUC/libsdldmd
- License: GPL-3.0 license

## xBRZ

- Upstream: https://sourceforge.net/projects/xbrz/
- License: GPL-3.0 license with an exception (compiled into libsdldmd)

## libppuc

- Upstream: https://github.com/PPUC/libppuc
- License: GPL-3.0 license

## libvpxhost

- Upstream: https://github.com/PPUC/libvpxhost
- License: GPL-3.0 license

## io-boards

- Upstream: https://github.com/PPUC/io-boards
- License: GPL-3.0 license (board firmware in `firmware/`, board simulator in `sim/`)

## Visual Pinball plugins

- Upstream: https://github.com/vpinball/vpinball
- Fork: https://github.com/PPUC/vpinball
- License: GPL-3.0-or-later; files without a license line remain under the Visual Pinball
  license (see vpinball's `LICENSE`)
- Plugins: AlphaDMD, AltSound, B2S, PinMAME, PUP, Serum, VNI

## mINI

- Upstream: https://github.com/metayeti/mINI
- License: MIT License

## unordered_dense

- Upstream: https://github.com/martinus/unordered_dense
- License: MIT License

## PinMAME

- Upstream: https://github.com/vpinball/pinmame
- License: BSD 3-Clause License for files marked `license:BSD-3-Clause`; all other files remain
  under PinMAME's "old MAME" license (see PinMAME's `LICENSE`)

## pinball-memory-maps (pinmame-nvram-maps)

- Upstream: https://github.com/tomlogic/pinball-memory-maps
- License: Open Database License 1.0 (ODbL), contents under the Database Contents License 1.0
  (DbCL)

## libaltsound

- Upstream: https://github.com/vpinball/libaltsound
- License: BSD 3-Clause License

## FFmpeg

- Upstream: https://github.com/FFmpeg/FFmpeg
- License: LGPL-2.1-or-later (built without `--enable-gpl` and `--enable-nonfree`)

## SDL3, SDL3_image, SDL3_mixer, SDL3_ttf

- Upstream: https://github.com/libsdl-org/SDL, https://github.com/libsdl-org/SDL_image,
  https://github.com/libsdl-org/SDL_mixer, https://github.com/libsdl-org/SDL_ttf
- License: zlib License

## FreeType, HarfBuzz, PlutoSVG, PlutoVG

- Upstream: https://freetype.org, https://github.com/harfbuzz/harfbuzz,
  https://github.com/sammycage/plutosvg, https://github.com/sammycage/plutovg
- License: FreeType License or GPL-2.0-or-later, MIT License, MIT License, MIT License
  (compiled into SDL3_ttf)

## Lua

- Upstream: https://www.lua.org/
- License: MIT License

## miniz

- Upstream: https://github.com/richgel999/miniz
- License: MIT License
- Staged into `third-party/miniz-src/` by `ppuc_stage_miniz_source` and compiled in

## yaml-cpp

- Upstream: https://github.com/jbeder/yaml-cpp
- License: MIT License

## libserialport

- Upstream: https://github.com/sigrokproject/libserialport
- License: LGPL-3.0-or-later (shared library)

## libusb

- Upstream: https://github.com/libusb/libusb
- License: LGPL-2.1-or-later (shared library)

## flite

- Upstream: https://github.com/festvox/flite
- License: BSD-style flite license

## eSpeak NG

- Upstream: https://github.com/espeak-ng/espeak-ng
- License: GPL-3.0-or-later

## komihash

- Upstream: https://github.com/avaneev/komihash
- License: MIT License

## miniz

- Upstream: https://github.com/richgel999/miniz
- License: MIT License

## LZ4

- Upstream: https://github.com/lz4/lz4
- License: BSD 2-Clause License

## cereal

- Upstream: https://github.com/USCiLab/cereal
- License: BSD 3-Clause License

## AppImage runtime and appimagetool

- Upstream: https://github.com/AppImage/type2-runtime, https://github.com/AppImage/appimagetool
- License: MIT
- Downloaded, pinned and checked by `platforms/linux/appimage/build.sh`; the runtime ships at
  the start of each Linux AppImage, appimagetool only builds it.

## libgpiod

- Upstream: https://git.kernel.org/pub/scm/libs/libgpiod/libgpiod.git
- License: LGPL-2.1-or-later
- From the build machine's `libgpiod-dev` (libzedmd needs it on aarch64); the aarch64 AppImage
  bundles the shared library.

## Notices

`THIRD-PARTY-NOTICES.md` in the repository root lists every component a release package
contains, with the revision, the license, the copyright notices and the license texts. Every
package ships it beside `LICENSE`.
