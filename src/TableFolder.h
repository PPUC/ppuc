#pragma once

#include <filesystem>
#include <string>

// A VPX per-table folder as a game: the one folder a game is distributed in, run
// by VPX (plugin-ppuc, see docs/VPX_PLUGIN.md) and by ppuc-pinmame alike.
//
//   <table folder>/
//     <Table>.vpx, <Table>.directb2s
//     <Table>.ppuc.yaml        game: ppuc/<name>  rom: <rom>  altsoundHardware: ...
//     ppuc/<name>/             the game folder: io-boards.yaml, game.yaml,
//                              ppuc.ini, rules/, state/ (written at runtime)
//     pupvideos/<rom>/         PUP pack
//     pinmame/                 roms/, nvram/, altsound/<rom>/, ...
//     music/                   background music
//
// `--game <table folder>` runs the game folder the .ppuc.yaml names. ppuc.ini
// and state/ are the game folder's; the media the game folder would otherwise
// hold (pinmame/, pupvideos/, music/) are the table folder's, where VPX expects
// them.
//
// Depends on nothing but the standard library: ppuc-menu and ppuc_tests use it.
// The .ppuc.yaml is read only for its top-level scalar keys; the VPX plugin's
// SideLoad.h reads the whole of it.
namespace tablefolder
{

struct TableFolder
{
  std::filesystem::path folder;    // the table folder
  std::filesystem::path sideLoad;  // <folder>/<Table>.ppuc.yaml
  std::filesystem::path table;     // <folder>/<Table>.vpx, whether or not it is there
  std::filesystem::path gameFolder;
  std::string rom;               // `rom:`, may be empty
  std::string altsoundHardware;  // `altsoundHardware:`, may be empty
};

// Whether the folder is a table folder rather than a game folder: it has no
// ppuc.ini and no io-boards.yaml of its own, but a *.ppuc.yaml.
bool IsTableFolder(const std::filesystem::path& folder);

// The table folder's .ppuc.yaml: of several, the one whose .vpx is there, else
// the first by name. Empty when there is none.
std::filesystem::path FindSideLoadFile(const std::filesystem::path& folder);

// Reads a table folder. `game:` is resolved against the table folder; a bare
// name that is no folder there is looked up in ppuc/. False, with pError set,
// when there is no .ppuc.yaml, it has no `game:`, or the game folder is not
// there.
bool ReadTableFolder(const std::filesystem::path& folder, TableFolder* pTable, std::string* pError);

}  // namespace tablefolder
