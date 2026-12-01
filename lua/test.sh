#!/bin/sh
# Runs the kit's offline tests (tests/test_kit.lua) in the sandbox of
# sim.lua, with a Lua built from the sources ppuc stages
# (third-party/lua-src, the version ppuc embeds) into lua/build.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
LUA=$HERE/build/lua
if [ ! -x "$LUA" ]; then
  SRC=${LUA_SRC:-$HERE/../third-party/lua-src}
  [ -f "$SRC/lua.c" ] || { echo "no Lua sources in $SRC (run a ppuc build first or set LUA_SRC)"; exit 1; }
  mkdir -p "$HERE/build"
  cc -O2 -std=c99 -DLUA_USE_POSIX -o "$LUA" $(ls "$SRC"/*.c | grep -v '/luac\.c$' | grep -v '/onelua\.c$') -lm
fi
rc=0
for t in "$HERE"/tests/test_*.lua; do
  echo "== $(basename "$t")"
  "$LUA" "$t" "$HERE" || rc=1
done
exit $rc
