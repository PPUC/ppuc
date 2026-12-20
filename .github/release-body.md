## Playing a PPUC table in Visual Pinball X

Download the zip whose name starts with **`ppuc-vpx-plugin`** for your computer
(`macos-arm64`: Mac with Apple silicon, `win-x64`: Windows 64 bit, `win-x86`: 32 bit VPX, `linux-x64`: Linux PC),
unzip it and run the installer beside its `ppuc` folder (`install.command`, `install.bat` or
`install.sh`). Visual Pinball X 10.9 or newer, started once before. Step by step:
[Play a PPUC table in Visual Pinball X](https://github.com/PPUC/ppuc#play-a-ppuc-table-in-visual-pinball-x).

To play in a web browser instead, take **`ppuc-vpx-web`**: Visual Pinball X's web version with PPUC
built in. Unzip it, serve the folder (`python3 -m http.server 8000` in it), open
`http://localhost:8000/vpinball.html` in Chrome or Edge and open the table folder:
[In a browser](https://github.com/PPUC/ppuc#play-a-ppuc-table-in-visual-pinball-x).

The `ppuc-<version>-…` zips are for running a real machine with PPUC's boards, the `.uf2` files
the boards' firmware. On Linux, **`PPUC-<version>-x86_64.AppImage`** (PC) or
**`PPUC-<version>-aarch64.AppImage`** (Raspberry Pi 4/5, 64-bit) is the same as one file, board
firmware inside: `chmod +x` it and start it, [Run a machine on
Linux](https://github.com/PPUC/ppuc#run-a-machine-on-linux-the-appimage).

## Changes

