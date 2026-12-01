// Tests for game packages: a .ppuc project file or a zipped game folder given to
// --game or put in the games folder, unpacked beside itself.
//
// What matters is what survives: the machine's own files in the unpacked folder
// (its state, PinMAME's nvram) must outlive a new version of the package copied
// over the old one, and nothing the package does not have may be written.

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "GamePackage.h"
#include "MenuGames.h"
#include "doctest.h"
#include "miniz.h"

namespace fs = std::filesystem;

namespace
{

struct TempDir
{
  fs::path path;
  TempDir()
  {
    path = fs::temp_directory_path() /
           ("ppuc_game_package_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(path);
  }
  ~TempDir()
  {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
};

void WriteZip(const fs::path& file, const std::vector<std::pair<std::string, std::string>>& entries)
{
  fs::remove(file);
  mz_zip_archive zip{};
  REQUIRE(mz_zip_writer_init_file(&zip, file.string().c_str(), 0));
  for (const auto& [name, bytes] : entries)
  {
    REQUIRE(mz_zip_writer_add_mem(&zip, name.c_str(), bytes.data(), bytes.size(), MZ_DEFAULT_COMPRESSION));
  }
  REQUIRE(mz_zip_writer_finalize_archive(&zip));
  mz_zip_writer_end(&zip);
}

std::string Read(const fs::path& file)
{
  std::ifstream in(file, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void Write(const fs::path& file, const std::string& text)
{
  fs::create_directories(file.parent_path());
  std::ofstream(file, std::ios::binary) << text;
}

}  // namespace

TEST_CASE("a project file is unpacked beside itself, without the tool's data")
{
  TempDir dir;
  const fs::path package = dir.path / "flash.ppuc";
  WriteZip(package, {{"io-boards.yaml", "boards: []\n"},
                     {"ppuc.ini", "[Game]\nRom=flash_l1\n"},
                     {"rules/0010-attract.lua", "-- attract\n"},
                     {"project/manifest.json", "{}"},
                     {"team/state.json", "{}"},
                     {"__MACOSX/._io-boards.yaml", "mac"}});
  REQUIRE(gamepackage::IsGamePackage(package));
  CHECK_FALSE(gamepackage::IsGamePackage(dir.path));

  fs::path folder;
  std::string error;
  REQUIRE_MESSAGE(gamepackage::UnpackGamePackage(package, &folder, &error), error);
  CHECK(folder == dir.path / ".flash.ppuc.game");
  CHECK(Read(folder / "io-boards.yaml") == "boards: []\n");
  CHECK(Read(folder / "rules" / "0010-attract.lua") == "-- attract\n");
  CHECK_FALSE(fs::exists(folder / "project"));
  CHECK_FALSE(fs::exists(folder / "team"));
  CHECK_FALSE(fs::exists(folder / "__MACOSX"));
}

TEST_CASE("a new version keeps the machine's files and drops what it no longer has")
{
  TempDir dir;
  const fs::path package = dir.path / "game.ppuc";
  WriteZip(package, {{"io-boards.yaml", "v1\n"}, {"rules/old.lua", "old\n"}, {"translite-on.png", "png"}});
  fs::path folder;
  std::string error;
  REQUIRE(gamepackage::UnpackGamePackage(package, &folder, &error));
  // What the machine writes while it runs.
  Write(folder / "state" / "highscores.yaml", "scores\n");
  Write(folder / "pinmame" / "nvram" / "game.nv", "nvram");
  const auto translite = fs::last_write_time(folder / "translite-on.png");

  WriteZip(package, {{"io-boards.yaml", "v2\n"}, {"rules/new.lua", "new\n"}, {"translite-on.png", "png"}});
  REQUIRE_MESSAGE(gamepackage::UnpackGamePackage(package, &folder, &error), error);
  CHECK(Read(folder / "io-boards.yaml") == "v2\n");
  CHECK(Read(folder / "rules" / "new.lua") == "new\n");
  CHECK_FALSE(fs::exists(folder / "rules" / "old.lua"));
  CHECK(Read(folder / "state" / "highscores.yaml") == "scores\n");
  CHECK(Read(folder / "pinmame" / "nvram" / "game.nv") == "nvram");
  // Unchanged: not written again.
  CHECK(fs::last_write_time(folder / "translite-on.png") == translite);
}

TEST_CASE("a package that is no game, or would leave its folder, is refused")
{
  TempDir dir;
  fs::path folder;
  std::string error;

  const fs::path notAGame = dir.path / "pictures.zip";
  WriteZip(notAGame, {{"a.png", "png"}});
  CHECK_FALSE(gamepackage::UnpackGamePackage(notAGame, &folder, &error));
  CHECK(error.find("no io-boards.yaml") != std::string::npos);

  const fs::path escaping = dir.path / "evil.ppuc";
  WriteZip(escaping, {{"io-boards.yaml", "x"}, {"../outside.txt", "x"}});
  CHECK_FALSE(gamepackage::UnpackGamePackage(escaping, &folder, &error));
  CHECK(error.find("would leave") != std::string::npos);
  CHECK_FALSE(fs::exists(dir.path / "outside.txt"));

  const fs::path broken = dir.path / "broken.ppuc";
  Write(broken, "not a zip");
  CHECK_FALSE(gamepackage::UnpackGamePackage(broken, &folder, &error));
}

TEST_CASE("the menu lists a package as a game and starts it by the package")
{
  TempDir dir;
  const fs::path package = dir.path / "Time Warp.ppuc";
  WriteZip(package, {{"io-boards.yaml", "boards: []\n"}, {"ppuc.ini", "[Menu]\nOrder=1\n"}});
  std::vector<std::string> skipped;
  const std::vector<menugames::GameFolder> games = menugames::ScanGamesDirectory(dir.path, &skipped);
  REQUIRE(games.size() == 1);
  CHECK(games[0].package == package);
  CHECK(games[0].folder == dir.path / ".Time Warp.ppuc.game");
  CHECK(games[0].title == "Time Warp");
  // The unpacked folder starts with a dot, so it is not a second game.
  CHECK(menugames::ScanGamesDirectory(dir.path, &skipped).size() == 1);
}
