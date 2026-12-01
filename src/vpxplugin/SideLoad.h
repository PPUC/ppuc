#pragma once

#include <cstdint>
#include <string>

#include "CoinDoor.h"

// A PPUC game played on an existing VPX table in place of its ROM, with
// neither the table nor the game changed.
//
// Beside the table, <table>.ppuc.yaml names the game folder:
//
//   game: ../trinity/out/vpx   # game.yaml and rules/; relative to this file
//   rom: dh_lx2                # optional: only when the table asks for this ROM
//   altsoundHardware: wpc95    # optional: the sound board the AltSound pack
//                              # was recorded from (AltSoundCommand::ParseHardware)
//   coinDoorButtons: 5, 6, 7, 8 # optional: escape, down, up, enter as the
//                              # table sends them; 0 for none. WPC's by default
//   coinDoorClosedSwitch: 22   # optional: closed while the door is; 0 for none
//                              # (the door counts as open). WPC's 22 by default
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
  // How the game's ppuc.soundCommand reaches an AltSound pack: split into the
  // bytes this generation's ROM would write. 0: handed over whole.
  uint64_t altsoundHardware = 0;
  // The coin door, for PPUC's service tools, when the file names it.
  bool hasCoinDoorButtons = false;
  CoinDoorButtons coinDoorButtons;
  int coinDoorClosedSwitch = -1;  // -1: not named
};

// <dir>/<stem>.ppuc.yaml for a table path. Empty for an empty path.
std::string SideLoadFileFor(const std::string& tablePath);

// Reads a side-load file. False, with `error`, when it is there but unusable
// (not YAML, no `game:`, a game folder without a game.yaml, an unknown
// `altsoundHardware:`, or coin door switches that are not numbers).
bool LoadSideLoad(const std::string& file, SideLoad* sideLoad, std::string* error);
