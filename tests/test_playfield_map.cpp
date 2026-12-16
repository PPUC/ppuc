// Tests for reading playfield/playfield.yaml, the devices' positions on the
// playfield picture the config tool writes for the tests.

#include <filesystem>
#include <fstream>

#include "PlayfieldMap.h"
#include "doctest.h"

namespace
{

struct Folder
{
  std::filesystem::path path;
  Folder() : path(std::filesystem::temp_directory_path() / "ppuc-playfield-map-test")
  {
    std::filesystem::remove_all(path);
    std::filesystem::create_directories(path / "playfield");
  }
  ~Folder() { std::filesystem::remove_all(path); }
  void Write(const std::string& name, const std::string& text) const
  {
    std::ofstream(path / "playfield" / name, std::ios::binary) << text;
  }
};

}  // namespace

TEST_CASE("PlayfieldMap: no file is an empty map, not an error")
{
  Folder folder;
  PlayfieldMap::Map map;
  std::string error;
  CHECK(PlayfieldMap::Load(folder.path.string(), &map, &error));
  CHECK(map.Empty());
}

TEST_CASE("PlayfieldMap: the lists by kind, the picture beside the file")
{
  Folder folder;
  folder.Write("playfield.png", "png");
  folder.Write("playfield.yaml",
               "picture: playfield.png\n"
               "switches:\n"
               "  - { number: 15, x: 0.94, y: 0.12, description: Shooter Lane }\n"
               "lamps:\n"
               "  - { number: 84, x: 0.26, y: 0.78 }\n"
               "  - { number: 84, x: 0.8, y: 0.78 }\n"
               "  - { number: 9, x: 1.5, y: -1 }\n"
               "  - { number: 10 }\n"
               "flashers:\n"
               "  - { number: 21, x: 0.9, y: 0.39 }\n");
  PlayfieldMap::Map map;
  std::string error;
  REQUIRE(PlayfieldMap::Load(folder.path.string(), &map, &error));
  CHECK_FALSE(map.Empty());
  CHECK(map.picture == (folder.path / "playfield" / "playfield.png").string());
  const auto shooter = map.Find(PlayfieldMap::Kind::Switch, 15);
  REQUIRE(shooter.size() == 1);
  CHECK(shooter[0]->description == "Shooter Lane");
  CHECK(PlayfieldMap::PictureY(*shooter[0]) == doctest::Approx(0.88f));
  CHECK(map.Find(PlayfieldMap::Kind::Lamp, 84).size() == 2);
  const auto clamped = map.Find(PlayfieldMap::Kind::Lamp, 9);
  REQUIRE(clamped.size() == 1);
  CHECK(clamped[0]->x == 1.0f);
  CHECK(clamped[0]->y == 0.0f);
  CHECK(map.Find(PlayfieldMap::Kind::Lamp, 10).empty());
  CHECK(map.Has(PlayfieldMap::Kind::Flasher));
  CHECK_FALSE(map.Has(PlayfieldMap::Kind::Coil));
}

TEST_CASE("PlayfieldMap: a picture outside the folder is not taken")
{
  Folder folder;
  folder.Write("playfield.yaml", "picture: ../io-boards.yaml\nswitches:\n  - { number: 1, x: 0.5, y: 0.5 }\n");
  PlayfieldMap::Map map;
  std::string error;
  REQUIRE(PlayfieldMap::Load(folder.path.string(), &map, &error));
  CHECK(map.picture.empty());
  CHECK(map.Empty());
}

TEST_CASE("PlayfieldMap: a broken file is an error")
{
  Folder folder;
  folder.Write("playfield.yaml", "switches: [ { number: \n");
  PlayfieldMap::Map map;
  std::string error;
  CHECK_FALSE(PlayfieldMap::Load(folder.path.string(), &map, &error));
  CHECK_FALSE(error.empty());
}
