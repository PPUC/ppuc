#pragma once

#include <filesystem>
#include <string>
#include <vector>

// True for a file the operating system left beside the real ones: macOS's
// AppleDouble "._name" companions on a FAT stick, .DS_Store, and any other dot
// file. Such a file holds a few KB of resource fork, so loading one as an mp3
// or a Lua script fails, and on a game folder copied from a Mac that is every
// file.
bool IsOperatingSystemMetadata(const std::filesystem::path& path);

// The rules scripts to load, in load order.
//
// `path` is either one .lua file, or a directory whose .lua files are taken in
// filename order. Not recursive. Fails, with `error` saying why, when the path
// is empty, is neither a file nor a directory, or is a directory without a
// single .lua file.
bool CollectRulesScripts(const std::string& path, std::vector<std::string>& scripts, std::string& error);

// PPUC's game kit (lua/kit, lua/README.md): the Lua framework script games
// are written on. A game asks for it in its game.yaml (`kit: true`); ppuc then
// loads the kit's files before the game's rules, so a game folder carries
// only its own rules. Where the kit is, first found: the environment's
// PPUC_KIT; lua/kit beside the ppuc executable or the VPX plugin; ../share/
// ppuc/lua/kit from there (an installed ppuc); the source tree this ppuc was
// built from (PPUC_LUA_KIT_DIR). Empty when none has 0100-kit-core.lua.
std::string FindLuaKit();

// Whether the game.yaml at `gameYaml` asks for the kit (`kit: true`). False
// for a missing file or key; `error` says why when the file cannot be read.
bool GameUsesLuaKit(const std::string& gameYaml, std::string& error);

// The kit's API level for add-ons: `version` in the kit's kit.yaml (lua/kit/
// kit.yaml). 0 when the kit has none (a kit from before add-ons).
int LuaKitVersion(const std::string& kitDir);

// The kit add-ons the game.yaml at `gameYaml` asks for, in its order
// (`kitAddons: [video]`). Empty for a missing file or key; `error` says why
// when the file cannot be read or the key is not a list of plain names
// (letters, digits, '-', '_').
std::vector<std::string> GameKitAddons(const std::string& gameYaml, std::string& error);

// A kit add-on (lua/README.md, "Add-ons"): a folder of Lua files a game
// carries in its addons/<name>/, loaded after the kit, described by its
// addon.yaml.
struct KitAddon
{
  std::string dir;
  std::string name;
  std::string version;
  std::string title;
  std::string author;
  std::string license;
  int requiresKit = 0;  // the lowest kit API level it needs (requires.kit)
};

// Reads the add-on in `dir` (its addon.yaml). Fails, with `error` saying why,
// without a manifest, without a name or a version, or when the name is not
// `expectedName` (the folder's name; empty: any).
bool ReadKitAddon(const std::string& dir, const std::string& expectedName, KitAddon& addon, std::string& error);

// "video 1.0.0 (PPUC, GPL-3.0-only) from <dir>", for the log.
std::string DescribeKitAddon(const KitAddon& addon);

// The scripts to load for a game: the kit's (when its game.yaml asks for
// it), then the add-ons it names (kitAddons, each from the game folder's
// addons/<name>/, its files in filename order), then the game's rules
// (CollectRulesScripts). A rules file with the name of a kit or add-on file is
// left out: a rules folder assembled the old way, with the kit copied in,
// loads the same kit once. `kitDir` says which kit was taken (empty: none),
// `addons` (when given) which add-ons. An add-on missing from the game folder,
// with a bad manifest or needing a newer kit than the one found, and add-ons
// asked for without the kit, are errors.
bool CollectGameScripts(const std::string& rulesPath, const std::string& gameYaml, std::vector<std::string>& scripts,
                        std::string& kitDir, std::string& error, std::vector<KitAddon>* addons = nullptr);

// A file the rules name, relative to the game folder, and only inside it: a
// rules file is content from a config tool, and nothing in it should reach the
// rest of the file system. False for an absolute path, a root name or any
// "..".
bool ResolveGameFilePath(const std::string& gameDir, const std::string& relative, std::string* absolute);
