// Tests for the firmware update rules ppuc-pinmame and ppuc-bus share
// (FirmwarePolicy). A wrong answer here writes a board's flash, so every
// refusal has a case.

#include <cstdio>
#include <filesystem>
#include <string>

#include "FirmwarePolicy.h"
#include "doctest.h"
#include "io-boards/PPUCProtocolV2.h"

using firmware::Board;
using firmware::Decision;
using firmware::Image;
using firmware::Rules;

namespace
{

Board BoardAt(uint8_t type, const char* version, uint32_t buildId = 0)
{
  Board board;
  board.responded = true;
  board.boardType = type;
  board.ordinal = firmware::OrdinalOf(version);
  board.buildId = buildId;
  return board;
}

Image ImageOf(const char* name) { return firmware::ImageFromFile(std::string("/x/") + name); }

}  // namespace

TEST_CASE("firmware policy: a chosen file is known by its name")
{
  const Image image = ImageOf("IO_16_8_1-0.5.12+1a2b3c4d.uf2");
  CHECK(image.found);
  CHECK(image.boardType == ppuc::v2::kBoardTypeIo16_8_1);
  CHECK(image.version == "0.5.12");
  CHECK(image.hasBuildId);
  CHECK(image.buildId == 0x1a2b3c4du);
  CHECK_FALSE(ImageOf("firmware.uf2").found);
  CHECK_FALSE(ImageOf("NotABoard-0.5.12.uf2").found);
}

TEST_CASE("firmware policy: the plan for one board")
{
  const uint8_t io = ppuc::v2::kBoardTypeIo16_8_1;
  const Rules none;

  CHECK(firmware::Plan(BoardAt(io, "0.5.11"), ImageOf("IO_16_8_1-0.5.12.uf2"), none) == Decision::Update);
  CHECK(firmware::Plan(BoardAt(io, "0.5.12"), ImageOf("IO_16_8_1-0.5.12.uf2"), none) == Decision::UpToDate);
  CHECK(firmware::Plan(Board{}, ImageOf("IO_16_8_1-0.5.12.uf2"), none) == Decision::NoAnswer);
  CHECK(firmware::Plan(BoardAt(io, "0.5.11"), Image{}, none) == Decision::NoImage);
  CHECK(firmware::Plan(BoardAt(io, "0.5.11"), ImageOf("Opto_16-0.5.12.uf2"), none) == Decision::OtherType);

  SUBCASE("older firmware only when allowed")
  {
    const Image older = ImageOf("IO_16_8_1-0.5.10.uf2");
    CHECK(firmware::Plan(BoardAt(io, "0.5.12"), older, none) == Decision::BoardNewer);
    Rules rules;
    rules.allowDowngrade = true;
    CHECK(firmware::Plan(BoardAt(io, "0.5.12"), older, rules) == Decision::Update);
  }

  SUBCASE("another build of the same version only when allowed")
  {
    const Image snapshot = ImageOf("IO_16_8_1-0.5.12+0000beef.uf2");
    CHECK(firmware::Plan(BoardAt(io, "0.5.12", 0xdead), snapshot, none) == Decision::OtherBuild);
    Rules rules;
    rules.allowDev = true;
    CHECK(firmware::Plan(BoardAt(io, "0.5.12", 0xdead), snapshot, rules) == Decision::Update);
    // Build id 0 is "not recorded", never a difference.
    CHECK(firmware::Plan(BoardAt(io, "0.5.12", 0), snapshot, rules) == Decision::UpToDate);
    CHECK(firmware::Plan(BoardAt(io, "0.5.12", 0xbeef), snapshot, rules) == Decision::UpToDate);
  }

  SUBCASE("a board type never run on hardware only when allowed")
  {
    const uint8_t matrix = ppuc::v2::kBoardTypeIo16x8Matrix;
    const Image image = ImageOf("IO_16x8_matrix-0.5.12.uf2");
    CHECK(firmware::Plan(BoardAt(matrix, "0.5.11"), image, none) == Decision::NotValidated);
    Rules rules;
    rules.allowUnvalidated = true;
    CHECK(firmware::Plan(BoardAt(matrix, "0.5.11"), image, rules) == Decision::Update);
  }
}

TEST_CASE("firmware policy: the newest image of a type in a folder")
{
  namespace fs = std::filesystem;
  const fs::path folder = fs::temp_directory_path() / "ppuc-firmware-policy-test";
  fs::remove_all(folder);
  fs::create_directories(folder);
  for (const char* name : {"IO_16_8_1-0.5.11.uf2", "IO_16_8_1-0.5.12.uf2", "IO_16_8_1-0.5.12+0000abcd.uf2",
                           "Opto_16-0.6.0.uf2", "README.md"})
  {
    std::FILE* f = std::fopen((folder / name).string().c_str(), "wb");
    REQUIRE(f != nullptr);
    std::fclose(f);
  }
  const Image io = firmware::FindNewestImage(folder.string().c_str(), ppuc::v2::kBoardTypeIo16_8_1);
  CHECK(io.found);
  CHECK(io.version == "0.5.12");
  CHECK(io.hasBuildId);  // the snapshot wins over the release of its version
  const Image matrix = firmware::FindNewestImage(folder.string().c_str(), ppuc::v2::kBoardTypeIo16x8Matrix);
  CHECK_FALSE(matrix.found);
  CHECK(firmware::FindNewestImage((folder / "missing").string().c_str(), 1).folderMissing);
  fs::remove_all(folder);
}
