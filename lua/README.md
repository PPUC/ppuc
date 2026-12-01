# PPUC's game kit (Lua)

The kit that ROM-less PPUC games (`engine: script`) build their rules on:
modes and their stacking, shots, layered lamp claims with colours, GI colour
programs per mode, settings and adjustments, languages, machine memory,
players and balls, multiball, novice play, attract tutorials, the scoreboard
and media. It is versioned here, with the Lua API it calls (`ppuc.*`), so a
kit and the ppuc it runs on always fit.

| Path | What |
|---|---|
| `kit/` | the kit, `0100-kit-core.lua` .. `0190-kit-game.lua`, loaded in filename order before a game's own rules |
| `sim.lua` | an offline stand-in for ppuc's Lua state: a sandbox with ppuc mocked and virtual time, for tests of the kit and of games |
| `tests/test_kit.lua` | the kit's own tests |
| `test.sh` | runs them, with a Lua built from `third-party/lua-src` (the version ppuc embeds) |

Each kit file starts with what it offers and how a game uses it.

## A game on the kit

A game's rules folder holds the kit's files first, then its own
(`machine.lua`, settings, modes, ...). Trinity's `tools/assemble.sh` shows
how: it copies (or links) `../ppuc/lua/kit/*.lua` and then the game's rules
into one flat folder in load order. Its tests load `../ppuc/lua/sim.lua`.

Generic game behaviour belongs here, not in a game: if two games would need
it, it is the kit's.

## Tests

```sh
lua/test.sh
```

Needs a ppuc build first (it stages the Lua sources).
