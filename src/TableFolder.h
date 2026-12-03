#pragma once

#include <filesystem>
#include <string>

// A VPX per-table folder as a game: the one folder a game is distributed in, run
// by VPX (plugin-ppuc, see docs/VPX_PLUGIN.md) and by ppuc-pinmame alike.
// config-tool-qt writes it (its core/project/TableFolder.h):
//
//   <table folder>/
//     <Table>.vpx, <Table>.directb2s
//     <Table>.ppuc.yaml        custom games: game: ppuc/<name>  rom: ...
//     ppuc/<name>/             the game folder: io-boards.yaml, game.yaml,
//                              ppuc.ini, rules/, music/, state/ (runtime)
//     pupvideos/<rom>/         PUP pack
//     pinmame/                 roms/<rom>.zip, nvram/, altsound/<rom>/, ...
//     cache/, user/            written by VPX, of no concern here
//
// `--game <table folder>` runs the game folder in ppuc/. Everything is the game
// folder's as usual (ppuc.ini, state/, music/, ...) except what VPX keeps beside
// the table: PinMAME's folder, the PUP pack and with them the AltSound pack.
//
// Depends on nothing but the standard library: ppuc-menu and ppuc_tests use it.
// The .ppuc.yaml is read only for its top-level scalar keys; the VPX plugin's
// SideLoad.h reads the whole of it.
namespace tablefolder
{

struct TableFolder
{
  std::filesystem::path folder;    // the table folder
  std::filesystem::path sideLoad;  // <folder>/<Table>.ppuc.yaml, empty when there is none
  // The table: the .ppuc.yaml's <Table>.vpx (whether or not it is there), else
  // the first .vpx by name, else empty. Its .directb2s is the backglass.
  std::filesystem::path table;
  std::filesystem::path gameFolder;
  std::string rom;               // `rom:`, may be empty
  std::string altsoundHardware;  // `altsoundHardware:`, may be empty
};

// Whether the folder is a table folder rather than a game folder: it has no
// ppuc.ini and no io-boards.yaml of its own, but a game folder (one with an
// io-boards.yaml) in ppuc/.
bool IsTableFolder(const std::filesystem::path& folder);

// The table folder's .ppuc.yaml: of several, the one whose .vpx is there, else
// the first by name. Empty when there is none.
std::filesystem::path FindSideLoadFile(const std::filesystem::path& folder);

// Reads a table folder. Its game folder is the one the .ppuc.yaml's `game:`
// names, relative to the table folder (a bare name is looked up in ppuc/), else
// the game folder in ppuc/, the first by name of several. False, with pError
// set, when there is none.
bool ReadTableFolder(const std::filesystem::path& folder, TableFolder* pTable, std::string* pError);

}  // namespace tablefolder
