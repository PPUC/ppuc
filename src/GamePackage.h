#pragma once

#include <filesystem>
#include <string>

// A game as one file: the config tool's project file (.ppuc), a zipped game
// folder or a zipped VPX table folder (.zip). All are zip archives whose top
// level is a game folder (with io-boards.yaml) or a table folder (with its game
// folder in ppuc/, see TableFolder.h), either directly or inside one folder
// that holds everything; a project file also carries the config tool's own data
// under project/ and team/, which a machine has no use for.
//
// ppuc reads its game folder from disk in many places (libppuc, PinMAME's ROMs,
// PUP, pictures, Lua), so a package is unpacked into a folder beside it and that
// folder is the game folder:
//
//   games/flash.ppuc  ->  games/.flash.ppuc.game/
//
// The folder is kept. Unpacking again writes only what changed in the package
// and removes only what it unpacked itself and the package no longer has, so the
// machine's own files there (state/, PinMAME's nvram/ and cfg/) survive a new
// version of the game copied over the old one. The leading dot keeps the folder
// out of the menu's list of games.
namespace gamepackage
{

// Whether the path names a package rather than a folder: a regular file ending
// in .ppuc or .zip.
bool IsGamePackage(const std::filesystem::path& path);

// The folder a package is unpacked into.
std::filesystem::path UnpackedFolderOf(const std::filesystem::path& package);

// Unpacks the package's game folder into UnpackedFolderOf(package). False, with
// pError set, when the package cannot be read, has neither io-boards.yaml nor
// ppuc/<game>/io-boards.yaml at its top level, has an entry that would leave the folder, or cannot be written.
bool UnpackGamePackage(const std::filesystem::path& package, std::filesystem::path* pFolder,
                       std::string* pError);

}  // namespace gamepackage
