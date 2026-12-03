// Tests for VPX table folders as games (TableFolder.h): the one folder a game is
// distributed in, which VPX plays and ppuc-pinmame --game runs alike.

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include "GamePackage.h"
#include "MenuGames.h"
#include "TableFolder.h"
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
           ("ppuc_table_folder_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(path);
  }
  ~TempDir()
  {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
};

void Write(const fs::path& file, const std::string& text)
{
  fs::create_directories(file.parent_path());
  std::ofstream(file, std::ios::binary) << text;
}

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

// A table folder as config-tool-qt writes it.
void WriteTable(const fs::path& table, const std::string& yaml = "game: ppuc/trinity\nrom: dh_lx2\n")
{
  Write(table / "Dirty Harry.vpx", "vpx");
  Write(table / "Dirty Harry.directb2s", "b2s");
  Write(table / "Dirty Harry.ppuc.yaml", yaml);
  Write(table / "ppuc" / "trinity" / "io-boards.yaml", "boards: []\n");
  Write(table / "ppuc" / "trinity" / "game.yaml", "game: {}\n");
  Write(table / "ppuc" / "trinity" / "ppuc.ini", "[Menu]\nTitle=Trinity\nOrder=2\n");
  Write(table / "ppuc" / "trinity" / "translite-on.png", "png");
  Write(table / "pupvideos" / "dh_lx2" / "triggers.pup", "pup");
  Write(table / "ppuc" / "trinity" / "music" / "theme.ogg", "ogg");
  // What VPX writes while it plays.
  Write(table / "cache" / "Dirty Harry" / "x.bin", "x");
  Write(table / "user" / "Dirty Harry.ini", "x");
}

}  // namespace

TEST_CASE("a table folder names its game folder in <Table>.ppuc.yaml")
{
  TempDir dir;
  const fs::path table = dir.path / "Dirty Harry";
  WriteTable(table,
             "# written by config-tool-qt\ngame: ppuc/trinity   # the game\nrom: \"dh_lx2\"\n"
             "altsoundHardware: wpc95\nswitchMap:\n  - 112:11\n");
  REQUIRE(tablefolder::IsTableFolder(table));
  tablefolder::TableFolder read;
  std::string error;
  REQUIRE_MESSAGE(tablefolder::ReadTableFolder(table, &read, &error), error);
  CHECK(read.folder == table);
  CHECK(read.sideLoad == table / "Dirty Harry.ppuc.yaml");
  CHECK(read.table == table / "Dirty Harry.vpx");
  CHECK(read.gameFolder == table / "ppuc" / "trinity");
  CHECK(read.rom == "dh_lx2");
  CHECK(read.altsoundHardware == "wpc95");
}

TEST_CASE("a ROM variant's table folder has no .ppuc.yaml: its game is the one in ppuc/")
{
  TempDir dir;
  const fs::path table = dir.path / "dirty-harry";
  Write(table / "ppuc" / "dirty-harry" / "io-boards.yaml", "boards: []\n");
  Write(table / "ppuc" / "dirty-harry" / "ppuc.ini", "[Game]\nRom=dh_lx2\n");
  Write(table / "pinmame" / "roms" / "dh_lx2.zip", "rom");
  Write(table / "ppuc" / "notes" / "readme.txt", "not a game");
  REQUIRE(tablefolder::IsTableFolder(table));
  tablefolder::TableFolder read;
  std::string error;
  REQUIRE_MESSAGE(tablefolder::ReadTableFolder(table, &read, &error), error);
  CHECK(read.gameFolder == table / "ppuc" / "dirty-harry");
  CHECK(read.sideLoad.empty());
  CHECK(read.table.empty());

  // With a table of its own, that is the table.
  Write(table / "Dirty Harry.vpx", "vpx");
  REQUIRE(tablefolder::ReadTableFolder(table, &read, &error));
  CHECK(read.table == table / "Dirty Harry.vpx");
}

TEST_CASE("a bare game name is looked up in ppuc/")
{
  TempDir dir;
  const fs::path table = dir.path / "table";
  WriteTable(table, "game: trinity\n");
  tablefolder::TableFolder read;
  std::string error;
  REQUIRE_MESSAGE(tablefolder::ReadTableFolder(table, &read, &error), error);
  CHECK(read.gameFolder == table / "ppuc" / "trinity");
}

TEST_CASE("of several .ppuc.yaml, the one with its table wins, else the first by name")
{
  TempDir dir;
  const fs::path table = dir.path / "table";
  WriteTable(table);
  Write(table / "A Other.ppuc.yaml", "game: ppuc/other\n");
  CHECK(tablefolder::FindSideLoadFile(table) == table / "Dirty Harry.ppuc.yaml");
  fs::remove(table / "Dirty Harry.vpx");
  CHECK(tablefolder::FindSideLoadFile(table) == table / "A Other.ppuc.yaml");
}

TEST_CASE("a game folder is no table folder, and a broken table folder says why")
{
  TempDir dir;
  const fs::path game = dir.path / "game";
  Write(game / "io-boards.yaml", "boards: []\n");
  Write(game / "Some.ppuc.yaml", "game: .\n");
  CHECK_FALSE(tablefolder::IsTableFolder(game));
  CHECK_FALSE(tablefolder::IsTableFolder(dir.path / "missing"));

  const fs::path noGame = dir.path / "nogame";
  Write(noGame / "T.ppuc.yaml", "rom: x\n");
  Write(noGame / "ppuc" / "empty" / "readme.txt", "x");
  CHECK_FALSE(tablefolder::IsTableFolder(noGame));
  std::string error;
  CHECK_FALSE(tablefolder::ReadTableFolder(noGame, nullptr, &error));
  CHECK(error.find("no game folder in ppuc/") != std::string::npos);

  const fs::path missing = dir.path / "missing-game";
  Write(missing / "T.ppuc.yaml", "game: ppuc/nowhere\n");
  Write(missing / "ppuc" / "other" / "io-boards.yaml", "boards: []\n");
  REQUIRE(tablefolder::IsTableFolder(missing));
  CHECK_FALSE(tablefolder::ReadTableFolder(missing, nullptr, &error));
  CHECK(error.find("is not there") != std::string::npos);
}

TEST_CASE("the menu lists a table folder by its game's card and starts the table folder")
{
  TempDir dir;
  WriteTable(dir.path / "Dirty Harry");
  Write(dir.path / "tmwrp" / "io-boards.yaml", "boards: []\n");
  std::vector<std::string> skipped;
  const std::vector<menugames::GameFolder> games = menugames::ScanGamesDirectory(dir.path, &skipped);
  REQUIRE(games.size() == 2);
  // tmwrp has Order 0, the table's game 2.
  CHECK(games[0].folder == dir.path / "tmwrp");
  CHECK(games[1].folder == dir.path / "Dirty Harry");
  CHECK(games[1].title == "Trinity");
  CHECK(games[1].configFile == dir.path / "Dirty Harry" / "ppuc" / "trinity" / "io-boards.yaml");
  CHECK(games[1].selectedImage == dir.path / "Dirty Harry" / "ppuc" / "trinity" / "translite-on.png");
}

TEST_CASE("a zipped table folder unpacks to a table folder, with or without its own folder in the zip")
{
  TempDir dir;
  const std::vector<std::pair<std::string, std::string>> files = {
      {"Dirty Harry.vpx", "vpx"},
      {"Dirty Harry.ppuc.yaml", "game: ppuc/trinity\nrom: dh_lx2\n"},
      {"ppuc/trinity/io-boards.yaml", "boards: []\n"},
      {"ppuc/trinity/ppuc.ini", "[Menu]\nTitle=Trinity\n"},
      {"pinmame/altsound/dh_lx2/altsound.csv", "csv"},
      {"ppuc/trinity/music/theme.ogg", "ogg"}};

  for (const std::string root : {std::string(), std::string("Dirty Harry/")})
  {
    CAPTURE(root);
    std::vector<std::pair<std::string, std::string>> entries;
    for (const auto& [name, bytes] : files)
    {
      entries.push_back({root + name, bytes});
    }
    entries.push_back({"__MACOSX/._Dirty Harry", "mac"});
    const fs::path package = dir.path / "Dirty Harry.zip";
    WriteZip(package, entries);

    fs::path folder;
    std::string error;
    REQUIRE_MESSAGE(gamepackage::UnpackGamePackage(package, &folder, &error), error);
    CHECK(fs::is_regular_file(folder / "pinmame" / "altsound" / "dh_lx2" / "altsound.csv"));
    CHECK_FALSE(fs::exists(folder / "Dirty Harry"));
    REQUIRE(tablefolder::IsTableFolder(folder));
    tablefolder::TableFolder table;
    REQUIRE_MESSAGE(tablefolder::ReadTableFolder(folder, &table, &error), error);
    CHECK(table.gameFolder == folder / "ppuc" / "trinity");

    std::vector<std::string> skipped;
    const std::vector<menugames::GameFolder> games = menugames::ScanGamesDirectory(dir.path, &skipped);
    REQUIRE(games.size() == 1);
    CHECK(games[0].package == package);
    CHECK(games[0].title == "Trinity");
    fs::remove_all(folder);
  }
}

TEST_CASE("a ROM variant's table package unpacks to its table folder")
{
  TempDir dir;
  const fs::path package = dir.path / "dirty-harry.zip";
  WriteZip(package, {{"dirty-harry/ppuc/dirty-harry/io-boards.yaml", "boards: []\n"},
                     {"dirty-harry/ppuc/dirty-harry/ppuc.ini", "[Game]\nRom=dh_lx2\n"},
                     {"dirty-harry/pinmame/roms/dh_lx2.zip", "rom"}});
  fs::path folder;
  std::string error;
  REQUIRE_MESSAGE(gamepackage::UnpackGamePackage(package, &folder, &error), error);
  CHECK(fs::is_regular_file(folder / "pinmame" / "roms" / "dh_lx2.zip"));
  REQUIRE(tablefolder::IsTableFolder(folder));
  tablefolder::TableFolder table;
  REQUIRE_MESSAGE(tablefolder::ReadTableFolder(folder, &table, &error), error);
  CHECK(table.gameFolder == folder / "ppuc" / "dirty-harry");
}
