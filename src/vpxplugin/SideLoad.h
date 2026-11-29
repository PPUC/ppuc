#pragma once

#include <string>

// A PPUC game played on an existing VPX table in place of its ROM, with
// neither the table nor the game changed.
//
// Beside the table, <table>.ppuc.yaml names the game folder:
//
//   game: ../trinity/out/vpx   # game.yaml and rules/; relative to this file
//   rom: dh_lx2                # optional: only when the table asks for this ROM
//
// When the file is there, plugin-ppuc answers the table's own
// CreateObject("VPinMAME.Controller") (and "B2S.Server", which would otherwise
// bind straight to PinMAME) for that table only. The game folder can be
// anywhere: a game's own repository, a folder of links into it, a copy.
struct SideLoad
{
  std::string file;        // the .ppuc.yaml this came from
  std::string gameFolder;  // absolute
  std::string rom;         // empty: any ROM the table asks for
};

// <dir>/<stem>.ppuc.yaml for a table path. Empty for an empty path.
std::string SideLoadFileFor(const std::string& tablePath);

// Reads a side-load file. False, with `error`, when it is there but unusable
// (not YAML, no `game:`, or a game folder without a game.yaml).
bool LoadSideLoad(const std::string& file, SideLoad* sideLoad, std::string* error);
