// Tests for finding the rules scripts of a game.
//
// Load order is API: rules files share one Lua state and later files build on
// earlier ones (Trinity's kit is numbered 0100-, 0110-, ...), so the order has
// to be the filename order on every host and every file system.

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "doctest.h"
#include "runtime/RulesScripts.h"

namespace
{
namespace fs = std::filesystem;

class TempDir
{
 public:
  TempDir()
  {
    static int counter = 0;
    m_path = fs::temp_directory_path() /
             ("ppuc_rules_scripts_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
              "_" + std::to_string(counter++));
    fs::create_directories(m_path);
  }
  ~TempDir()
  {
    std::error_code ec;
    fs::remove_all(m_path, ec);
  }
  void Touch(const std::string& name) const { std::ofstream(m_path / name) << "-- " << name << "\n"; }
  const fs::path& path() const { return m_path; }

 private:
  fs::path m_path;
};

std::vector<std::string> Names(const std::vector<std::string>& paths)
{
  std::vector<std::string> names;
  for (const std::string& p : paths)
  {
    names.push_back(fs::path(p).filename().string());
  }
  return names;
}
}  // namespace

TEST_CASE("a rules directory loads its .lua files in filename order")
{
  TempDir dir;
  dir.Touch("0190-kit-game.lua");
  dir.Touch("0100-kit-core.lua");
  dir.Touch("rules.lua");
  dir.Touch("README.md");
  fs::create_directory(dir.path() / "modes.lua");  // a directory, however named

  std::vector<std::string> scripts;
  std::string error;
  REQUIRE(CollectRulesScripts(dir.path().string(), scripts, error));
  CHECK(error.empty());
  CHECK(Names(scripts) == std::vector<std::string>{"0100-kit-core.lua", "0190-kit-game.lua", "rules.lua"});
}

TEST_CASE("files the operating system left behind are not rules")
{
  TempDir dir;
  dir.Touch("rules.lua");
  dir.Touch("._rules.lua");
  dir.Touch(".hidden.lua");

  std::vector<std::string> scripts;
  std::string error;
  REQUIRE(CollectRulesScripts(dir.path().string(), scripts, error));
  CHECK(Names(scripts) == std::vector<std::string>{"rules.lua"});
  CHECK(IsOperatingSystemMetadata("/x/._song.mp3"));
  CHECK(IsOperatingSystemMetadata(".DS_Store"));
  CHECK_FALSE(IsOperatingSystemMetadata("/x/song.mp3"));
}

TEST_CASE("a single file is its own list, whatever its extension")
{
  TempDir dir;
  dir.Touch("game.rules");
  std::vector<std::string> scripts;
  std::string error;
  REQUIRE(CollectRulesScripts((dir.path() / "game.rules").string(), scripts, error));
  CHECK(Names(scripts) == std::vector<std::string>{"game.rules"});
}

TEST_CASE("empty, missing and script-less rules paths fail with a reason")
{
  std::vector<std::string> scripts{"stale"};
  std::string error;

  CHECK_FALSE(CollectRulesScripts("", scripts, error));
  CHECK(error == "Rules path is empty");
  CHECK(scripts.empty());

  TempDir dir;
  CHECK_FALSE(CollectRulesScripts((dir.path() / "missing").string(), scripts, error));
  CHECK(error == "Rules path is not a file or directory");

  dir.Touch("notes.txt");
  CHECK_FALSE(CollectRulesScripts(dir.path().string(), scripts, error));
  CHECK(error == "Lua rules directory contains no .lua files");
}

#ifndef _WIN32  // setenv
TEST_CASE("a game with kit: true gets PPUC's game kit before its rules, once")
{
  TempDir kit;
  kit.Touch("0100-kit-core.lua");
  kit.Touch("0190-kit-game.lua");
  TempDir game;
  fs::create_directories(game.path() / "rules");
  std::ofstream(game.path() / "game.yaml") << "kit: true\n";
  std::ofstream(game.path() / "rules" / "0400-machine.lua") << "-- machine\n";
  std::ofstream(game.path() / "rules" / "0100-kit-core.lua") << "-- an old copy of the kit\n";
  setenv("PPUC_KIT", kit.path().string().c_str(), 1);

  std::vector<std::string> scripts;
  std::string kitDir, error;
  REQUIRE(CollectGameScripts((game.path() / "rules").string(), (game.path() / "game.yaml").string(), scripts, kitDir,
                             error));
  CHECK(error.empty());
  CHECK(kitDir == kit.path().string());
  REQUIRE(scripts.size() == 3);
  CHECK(Names(scripts) == std::vector<std::string>{"0100-kit-core.lua", "0190-kit-game.lua", "0400-machine.lua"});
  CHECK(fs::path(scripts[0]).parent_path() == kit.path());   // the kit's, not the old copy

  // without kit: true only the game's own files
  std::ofstream(game.path() / "game.yaml") << "emGame: {}\n";
  REQUIRE(CollectGameScripts((game.path() / "rules").string(), (game.path() / "game.yaml").string(), scripts, kitDir,
                             error));
  CHECK(kitDir.empty());
  CHECK(Names(scripts) == std::vector<std::string>{"0100-kit-core.lua", "0400-machine.lua"});

  // asked for but not found
  setenv("PPUC_KIT", (game.path() / "nowhere").string().c_str(), 1);
  std::ofstream(game.path() / "game.yaml") << "kit: true\n";
  // the source tree's kit (PPUC_LUA_KIT_DIR) is still found after PPUC_KIT
  CHECK(CollectGameScripts((game.path() / "rules").string(), (game.path() / "game.yaml").string(), scripts, kitDir,
                           error));
  CHECK(!kitDir.empty());
  unsetenv("PPUC_KIT");
}

TEST_CASE("kitAddons: a game's add-ons from its own folder, after the kit, checked by their manifests")
{
  TempDir kit;
  kit.Touch("0100-kit-core.lua");
  std::ofstream(kit.path() / "kit.yaml") << "version: 2\n";
  // the kit's own addons/ is not looked in: a game carries its add-ons
  fs::create_directories(kit.path() / "addons" / "extra");
  std::ofstream(kit.path() / "addons" / "extra" / "addon.yaml") << "name: extra\nversion: 9.0.0\n";
  std::ofstream(kit.path() / "addons" / "extra" / "0500-extra.lua") << "-- the kit's extra\n";
  TempDir game;
  fs::create_directories(game.path() / "rules");
  fs::create_directories(game.path() / "addons" / "video");
  std::ofstream(game.path() / "addons" / "video" / "addon.yaml")
      << "name: video\nversion: 1.0.0\nauthor: PPUC\nlicense: GPL-3.0-only\nrequires:\n  kit: 1\n";
  std::ofstream(game.path() / "addons" / "video" / "0200-kit-video.lua") << "-- video\n";
  std::ofstream(game.path() / "addons" / "video" / "0210-kit-video-gallery.lua") << "-- gallery\n";
  fs::create_directories(game.path() / "addons" / "extra");
  std::ofstream(game.path() / "addons" / "extra" / "addon.yaml") << "name: extra\nversion: 0.1.0\n";
  std::ofstream(game.path() / "addons" / "extra" / "0500-extra.lua") << "-- the game's extra\n";
  std::ofstream(game.path() / "rules" / "0400-machine.lua") << "-- machine\n";
  std::ofstream(game.path() / "rules" / "0200-kit-video.lua") << "-- an old copy\n";
  std::ofstream(game.path() / "game.yaml") << "kit: true\nkitAddons: [video, extra]\n";
  setenv("PPUC_KIT", kit.path().string().c_str(), 1);
  CHECK(LuaKitVersion(kit.path().string()) == 2);

  std::vector<std::string> scripts;
  std::vector<KitAddon> addons;
  std::string kitDir, error;
  REQUIRE(CollectGameScripts((game.path() / "rules").string(), (game.path() / "game.yaml").string(), scripts, kitDir,
                             error, &addons));
  CHECK(error.empty());
  CHECK(Names(scripts) == std::vector<std::string>{"0100-kit-core.lua", "0200-kit-video.lua",
                                                   "0210-kit-video-gallery.lua", "0500-extra.lua", "0400-machine.lua"});
  CHECK(fs::path(scripts[1]).parent_path() == game.path() / "addons" / "video");
  CHECK(fs::path(scripts[3]).parent_path() == game.path() / "addons" / "extra");
  REQUIRE(addons.size() == 2);
  CHECK(addons[0].name == "video");
  CHECK(addons[0].version == "1.0.0");
  CHECK(addons[0].requiresKit == 1);
  CHECK(DescribeKitAddon(addons[0]).rfind("video 1.0.0 (PPUC, GPL-3.0-only) from ", 0) == 0);

  // without kitAddons the kit's top level alone (the rules' own copy then loads)
  std::ofstream(game.path() / "game.yaml") << "kit: true\n";
  REQUIRE(CollectGameScripts((game.path() / "rules").string(), (game.path() / "game.yaml").string(), scripts, kitDir,
                             error, &addons));
  CHECK(Names(scripts) == std::vector<std::string>{"0100-kit-core.lua", "0200-kit-video.lua", "0400-machine.lua"});
  CHECK(fs::path(scripts[1]).parent_path() == game.path() / "rules");
  CHECK(addons.empty());

  const auto fails = [&](const char* gameYaml, const char* why)
  {
    std::ofstream(game.path() / "game.yaml") << gameYaml;
    CHECK_FALSE(CollectGameScripts((game.path() / "rules").string(), (game.path() / "game.yaml").string(), scripts,
                                   kitDir, error));
    CHECK_MESSAGE(error.find(why) != std::string::npos, error);
  };
  // not in the game folder (the kit's has none to offer), without the kit, a path
  fails("kit: true\nkitAddons: [nowhere]\n", "no addons/nowhere");
  fails("kitAddons: [video]\n", "without the kit");
  fails("kit: true\nkitAddons: [../video]\n", "not an add-on name");
  // a manifest missing, naming another add-on, needing a newer kit
  fs::remove(game.path() / "addons" / "extra" / "addon.yaml");
  fails("kit: true\nkitAddons: [extra]\n", "has no addon.yaml");
  std::ofstream(game.path() / "addons" / "extra" / "addon.yaml") << "name: other\nversion: 1.0.0\n";
  fails("kit: true\nkitAddons: [extra]\n", "not 'extra'");
  std::ofstream(game.path() / "addons" / "extra" / "addon.yaml") << "name: extra\nversion: 1.0.0\nrequires: {kit: 3}\n";
  fails("kit: true\nkitAddons: [extra]\n", "needs the kit's level 3");
  unsetenv("PPUC_KIT");
}
#endif
