// Tests for PPUC's own machine adjustments and for when the machine's state is
// written to the game folder.
//
// The property worth protecting: a machine nobody adjusted runs exactly as its
// game folder configures it. Adjustments only ever move away from that.

#include <chrono>
#include <filesystem>
#include <string>

#include "doctest.h"
#include "runtime/MachineAdjustments.h"
#include "runtime/MachineStore.h"

namespace
{
namespace fs = std::filesystem;

MachineBaseConfig Base()
{
  MachineBaseConfig base;
  base.playfieldAssist = true;
  base.tilt.switches = {14};
  base.tilt.warnings = 3;
  base.ballSave.enabled = true;
  base.ballSave.durationMs = 8000;
  base.hasGameConfig = true;
  base.game.ballsPerGame = 3;
  base.game.maxPlayers = 4;
  base.game.freePlay = false;
  base.game.match.enabled = true;
  return base;
}

class TempGameDir
{
 public:
  TempGameDir()
  {
    static int counter = 0;
    m_path = fs::temp_directory_path() /
             ("ppuc_machine_store_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
              "_" + std::to_string(counter++));
    fs::create_directories(m_path);
  }
  ~TempGameDir()
  {
    std::error_code ec;
    fs::remove_all(m_path, ec);
  }
  std::string path() const { return m_path.string(); }
  bool Has(const char* file) const { return fs::exists(m_path / "state" / file); }

 private:
  fs::path m_path;
};
}  // namespace

TEST_CASE("unadjusted, the machine runs as its game folder says")
{
  Adjustments adjustments;
  const MachineBaseConfig base = Base();
  DefineMachineAdjustments(adjustments, base);
  const AdjustedMachineConfig adjusted = ApplyMachineAdjustments(adjustments, base);

  CHECK(adjusted.tilt.warnings == 3);
  CHECK(adjusted.ballSave.enabled);
  CHECK(adjusted.ballSave.durationMs == 8000);
  CHECK(adjusted.game.ballsPerGame == 3);
  CHECK(adjusted.game.maxPlayers == 4);
  CHECK_FALSE(adjusted.game.freePlay);
  CHECK(adjusted.game.match.enabled);
  CHECK(adjusted.switchReportGames == 10);
}

TEST_CASE("adjustments override the game folder")
{
  Adjustments adjustments;
  const MachineBaseConfig base = Base();
  DefineMachineAdjustments(adjustments, base);
  std::string error;
  REQUIRE(adjustments.Set("tilt_warnings", StateValue::Number(1), nullptr, &error));
  REQUIRE(adjustments.Set("ball_save_seconds", StateValue::Number(0), nullptr, &error));
  REQUIRE(adjustments.Set("balls_per_game", StateValue::Number(5), nullptr, &error));
  REQUIRE(adjustments.Set("free_play", StateValue::Boolean(true), nullptr, &error));
  REQUIRE(adjustments.Set("switch_report_games", StateValue::Number(0), nullptr, &error));

  const AdjustedMachineConfig adjusted = ApplyMachineAdjustments(adjustments, base);
  CHECK(adjusted.tilt.warnings == 1);
  CHECK_FALSE(adjusted.ballSave.enabled);  // 0 s turns it off
  CHECK(adjusted.game.ballsPerGame == 5);
  CHECK(adjusted.game.freePlay);
  CHECK(adjusted.switchReportGames == 0);
}

TEST_CASE("only adjustments that mean something on this machine are offered")
{
  MachineBaseConfig base = Base();
  base.playfieldAssist = false;  // a ROM game without the assist
  base.hasGameConfig = false;
  Adjustments adjustments;
  DefineMachineAdjustments(adjustments, base);
  CHECK_FALSE(adjustments.Has("tilt_warnings"));
  CHECK_FALSE(adjustments.Has("ball_save_seconds"));
  CHECK_FALSE(adjustments.Has("balls_per_game"));
  CHECK(adjustments.Has("switch_report_games"));
}

TEST_CASE("players can be lowered from the configured count but not raised above it")
{
  Adjustments adjustments;
  const MachineBaseConfig base = Base();
  DefineMachineAdjustments(adjustments, base);
  std::string error;
  CHECK(adjustments.Set("max_players", StateValue::Number(2), nullptr, &error));
  CHECK(ApplyMachineAdjustments(adjustments, base).game.maxPlayers == 2);
  StateValue applied;
  adjustments.Set("max_players", StateValue::Number(6), &applied, &error);
  CHECK(ApplyMachineAdjustments(adjustments, base).game.maxPlayers <= 4);
}

TEST_CASE("without a game folder the store keeps everything for this session only")
{
  MachineStore store;
  CHECK_FALSE(store.Open(""));
  CHECK_FALSE(store.IsPersistent());
  std::string error;
  REQUIRE(store.machineMemory.Set("champion", StateValue::Number(1), &error));
  store.Service(false, 1000, true);  // nothing to write to, and no crash
}

TEST_CASE("machine memory is written between games, at most every few seconds")
{
  TempGameDir dir;
  MachineStore store;
  REQUIRE(store.Open(dir.path()));
  std::string error;

  // During a game: kept, not written.
  store.Service(true, 1000, false);
  REQUIRE(store.machineMemory.Set("champion", StateValue::Number(1), &error));
  store.Service(true, 2000, false);
  CHECK_FALSE(dir.Has("memory.txt"));

  // The game ends: written at once.
  store.Service(false, 3000, false);
  CHECK(dir.Has("memory.txt"));

  // Outside a game, a new value waits for the interval.
  fs::remove(fs::path(dir.path()) / "state" / "memory.txt");
  REQUIRE(store.machineMemory.Set("champion", StateValue::Number(2), &error));
  store.Service(false, 3000 + MachineStore::kMachineMemoryWriteMs - 1, false);
  CHECK_FALSE(dir.Has("memory.txt"));
  store.Service(false, 3000 + MachineStore::kMachineMemoryWriteMs, false);
  CHECK(dir.Has("memory.txt"));
}

TEST_CASE("what was saved is there again after a restart")
{
  TempGameDir dir;
  {
    MachineStore store;
    REQUIRE(store.Open(dir.path()));
    DefineMachineAdjustments(store.adjustments, Base());
    std::string error;
    REQUIRE(store.adjustments.Set("balls_per_game", StateValue::Number(5), nullptr, &error));
    REQUIRE(store.machineMemory.Set("champion", StateValue::String("ABC"), &error));
    store.Service(false, 0, true);
  }
  MachineStore store;
  REQUIRE(store.Open(dir.path()));
  DefineMachineAdjustments(store.adjustments, Base());
  CHECK(store.adjustments.GetNumber("balls_per_game", 0) == 5);
  StateValue champion;
  REQUIRE(store.machineMemory.Get("champion", &champion));
  CHECK(champion.text == "ABC");
}
