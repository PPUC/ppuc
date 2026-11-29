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
