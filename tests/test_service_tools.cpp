// Tests for the service tools shared by ppuc-pinmame and plugin-ppuc: the
// Adjustments screen (tools/AdjustmentsTool.h), the VPX menu behind the coin
// door (vpxplugin/VpxServiceTools.h), and a VPX game whose operator changes an
// adjustment with the coin door buttons.

#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "Adjustments.h"
#include "doctest.h"
#include "tools/AdjustmentsTool.h"
#include "vpxplugin/VpxGameController.h"
#include "vpxplugin/VpxServiceTools.h"

namespace
{
namespace fs = std::filesystem;

// Two adjustments: a number of seconds and a choice.
void Define(Adjustments& adjustments)
{
  std::string error;
  Adjustments::Definition seconds;
  seconds.name = "bounty_time";
  seconds.label = "Bounty time";
  seconds.group = "Game";
  seconds.about = "Seconds to collect the bounty.";
  seconds.min = 5;
  seconds.max = 30;
  seconds.step = 5;
  seconds.unit = "s";
  seconds.defaultValue = StateValue::Number(10);
  REQUIRE_MESSAGE(adjustments.Define(seconds, &error), error);

  Adjustments::Definition difficulty;
  difficulty.name = "difficulty";
  difficulty.label = "Difficulty";
  difficulty.group = "Game";
  difficulty.kind = Adjustments::Kind::Choice;
  difficulty.choices = {"Easy", "Normal", "Hard"};
  difficulty.defaultValue = StateValue::String("Normal");
  REQUIRE_MESSAGE(adjustments.Define(difficulty, &error), error);
}

struct ToolHarness
{
  Adjustments adjustments;
  std::vector<std::string> changed;
  tools::AdjustmentsTool tool{adjustments, [this](const std::string& name) { changed.push_back(name); }};

  ToolHarness()
  {
    Define(adjustments);
    tool.Open();
  }
};
}  // namespace

TEST_CASE("AdjustmentsTool: a value is edited on a copy and kept on ENTER")
{
  ToolHarness h;
  CHECK(h.tool.OnKey(tools::Key::Enter) == tools::AdjustmentsTool::Result::Stay);
  CHECK(h.tool.IsEditing());
  h.tool.OnKey(tools::Key::Up);  // UP is more
  h.tool.OnKey(tools::Key::Up);
  // Not stored yet: the page shows the value being edited, the store the old.
  CHECK(h.adjustments.GetNumber("bounty_time", 0) == 10);
  const tools::Page editing = h.tool.BuildPage();
  CHECK(editing.rows[0].value == "< 20 s >");
  CHECK(editing.rows[0].tone == tools::PageRow::Tone::Attention);
  CHECK(editing.keys.find("ENTER keeps") != std::string::npos);

  h.tool.OnKey(tools::Key::Enter);
  CHECK_FALSE(h.tool.IsEditing());
  CHECK(h.adjustments.GetNumber("bounty_time", 0) == 20);
  REQUIRE(h.changed.size() == 1);
  CHECK(h.changed[0] == "bounty_time");

  const tools::Page kept = h.tool.BuildPage();
  CHECK(kept.rows[0].value == "20 s");
  CHECK(kept.rows[0].tone == tools::PageRow::Tone::Changed);
  CHECK(kept.about.find("Default: 10 s") != std::string::npos);
}

TEST_CASE("AdjustmentsTool: ESC while editing gives up and costs nothing")
{
  ToolHarness h;
  h.tool.OnKey(tools::Key::Down);  // Difficulty
  h.tool.OnKey(tools::Key::Enter);
  h.tool.OnKey(tools::Key::Up);
  CHECK(h.tool.OnKey(tools::Key::Escape) == tools::AdjustmentsTool::Result::Stay);
  CHECK_FALSE(h.tool.IsEditing());
  CHECK(h.adjustments.Display("difficulty") == "Normal");
  CHECK(h.changed.empty());
  // Nothing left to cancel: back to the menu.
  CHECK(h.tool.OnKey(tools::Key::Escape) == tools::AdjustmentsTool::Result::Leave);
}

TEST_CASE("AdjustmentsTool: the list wraps, and a value kept unchanged is no change")
{
  ToolHarness h;
  const tools::Page page = h.tool.BuildPage();
  REQUIRE(page.rows.size() == 3);
  CHECK(page.rows[0].label == "Game: Bounty time");
  CHECK(page.rows[2].label == "Restore all defaults");
  h.tool.OnKey(tools::Key::Up);  // from the first row to the last
  CHECK(h.tool.Selection() == 2);
  h.tool.OnKey(tools::Key::Down);
  CHECK(h.tool.Selection() == 0);

  h.tool.OnKey(tools::Key::Enter);
  h.tool.OnKey(tools::Key::Enter);
  CHECK(h.changed.empty());
}

TEST_CASE("AdjustmentsTool: restoring the defaults asks first, starting on No")
{
  ToolHarness h;
  std::string error;
  REQUIRE(h.adjustments.Set("bounty_time", StateValue::Number(25), nullptr, &error));
  REQUIRE(h.adjustments.Set("difficulty", StateValue::String("Hard"), nullptr, &error));

  h.tool.OnKey(tools::Key::Up);  // the restore row
  h.tool.OnKey(tools::Key::Enter);
  REQUIRE(h.tool.IsConfirming());
  tools::Page question = h.tool.BuildPage();
  CHECK(question.kind == tools::Page::Kind::Confirm);
  CHECK_FALSE(question.yes);

  // A stray ENTER says No.
  h.tool.OnKey(tools::Key::Enter);
  CHECK_FALSE(h.tool.IsConfirming());
  CHECK(h.adjustments.GetNumber("bounty_time", 0) == 25);

  h.tool.OnKey(tools::Key::Enter);
  h.tool.OnKey(tools::Key::Up);
  CHECK(h.tool.BuildPage().yes);
  h.tool.OnKey(tools::Key::Enter);
  CHECK(h.adjustments.GetNumber("bounty_time", 0) == 10);
  CHECK(h.adjustments.Display("difficulty") == "Normal");
  CHECK(h.changed.size() == 2);
  CHECK(h.tool.BuildPage().kind == tools::Page::Kind::List);
}

namespace
{
struct MenuHarness
{
  Adjustments adjustments;
  std::vector<std::string> changed;
  VpxServiceTools tools{adjustments, [this](const std::string& name) { changed.push_back(name); }};

  MenuHarness()
  {
    Define(adjustments);
    tools.Configure(VpxGameController::WpcCoinDoorButtons(), VpxGameController::kWpcCoinDoorClosedSwitch);
    tools.SetAvailable(true);
  }

  // A press and its release, as a table sends a key; whether they were the
  // tools'.
  bool Press(int number)
  {
    const bool down = tools.OnSwitch(number, true);
    const bool up = tools.OnSwitch(number, false);
    CHECK(down == up);  // a release goes where its press went
    return down;
  }

  tools::Page Page()
  {
    bool open = false;
    tools::Page page;
    tools.Feed().ReadIfNewer(&version, &open, &page);
    return open ? page : tools::Page{};
  }

  uint64_t version = 0;
};

constexpr int kEscape = 5;
constexpr int kDown = 6;
constexpr int kUp = 7;
constexpr int kEnter = 8;
constexpr int kDoor = 22;
}  // namespace

TEST_CASE("VpxServiceTools: with the door closed the buttons are the game's")
{
  MenuHarness h;
  CHECK_FALSE(h.tools.OnSwitch(kDoor, true));  // the door switch is always the game's
  CHECK_FALSE(h.Press(kEnter));
  CHECK_FALSE(h.Press(kUp));
  CHECK_FALSE(h.tools.IsOpen());
  CHECK_FALSE(h.tools.Feed().IsOpen());
}

TEST_CASE("VpxServiceTools: with the door open ENTER opens the menu, and the tools have the buttons")
{
  MenuHarness h;
  h.tools.OnSwitch(kDoor, true);
  h.tools.OnSwitch(kDoor, false);  // opened
  CHECK_FALSE(h.Press(kUp));       // UP is the game's until the tools are up
  CHECK(h.Press(kEnter));
  REQUIRE(h.tools.IsOpen());
  tools::Page menu = h.Page();
  CHECK(menu.title == "PPUC TOOLS");
  REQUIRE(menu.rows.size() == 1);
  CHECK(menu.rows[0].label == "Adjustments");

  CHECK(h.Press(kEnter));
  CHECK(h.tools.InAdjustments());
  CHECK(h.Page().title == "ADJUSTMENTS");

  // Bounty time: ENTER, UP, ENTER.
  CHECK(h.Press(kEnter));
  CHECK(h.Press(kUp));
  CHECK(h.Page().rows[0].value == "< 15 s >");
  CHECK(h.Press(kEnter));
  CHECK(h.adjustments.GetNumber("bounty_time", 0) == 15);
  CHECK(h.changed == std::vector<std::string>{"bounty_time"});

  // ESC: to the menu, then closed, and the buttons are the game's again.
  CHECK(h.Press(kEscape));
  CHECK_FALSE(h.tools.InAdjustments());
  CHECK(h.tools.IsOpen());
  CHECK(h.Press(kEscape));
  CHECK_FALSE(h.tools.IsOpen());
  CHECK_FALSE(h.tools.Feed().IsOpen());
  CHECK_FALSE(h.Press(kDown));
}

TEST_CASE("VpxServiceTools: a press held while the tools close is released to the tools")
{
  MenuHarness h;
  CHECK(h.Press(kEnter));  // no door switch seen: the door counts as open
  CHECK(h.tools.OnSwitch(kEscape, true));
  CHECK_FALSE(h.tools.IsOpen());
  // The game never saw the press, so it must not see the release either.
  CHECK(h.tools.OnSwitch(kEscape, false));
}

TEST_CASE("VpxServiceTools: without a screen to draw on, ENTER stays the game's")
{
  MenuHarness h;
  h.tools.SetAvailable(false);
  CHECK_FALSE(h.Press(kEnter));
  CHECK_FALSE(h.tools.IsOpen());

  h.tools.SetAvailable(true);
  CHECK(h.Press(kEnter));
  h.tools.SetAvailable(false);  // the screen went away: the tools close
  CHECK_FALSE(h.tools.IsOpen());
}

TEST_CASE("VpxServiceTools: with the door open UP and DOWN are VPX's volume, and the notice says so")
{
  MenuHarness h;
  std::vector<int> steps;
  h.tools.SetVolume([&steps](int direction) { steps.push_back(direction); });

  // Door closed: the game's, and nothing to report.
  h.tools.OnSwitch(kDoor, true, 1000);
  CHECK_FALSE(h.Press(kUp));
  CHECK(steps.empty());
  CHECK(h.tools.Notice().At(1000).kind == tools::Notice::Kind::None);

  // Opened: COIN DOOR OPEN with the way into the tools, and a tone.
  h.tools.OnSwitch(kDoor, false, 2000);
  tools::Notice notice = h.tools.Notice().At(2000);
  CHECK(notice.kind == tools::Notice::Kind::CoinDoor);
  REQUIRE(notice.lines.size() == 3);
  CHECK(notice.lines[2] == "PRESS ENTER FOR PPUC TOOLS");
  CHECK(h.tools.Notice().TakeTone(2000));

  // UP and DOWN: the volume, never the game.
  CHECK(h.tools.OnSwitch(kUp, true, 3000));
  CHECK(h.tools.OnSwitch(kUp, false, 3050));
  CHECK(h.tools.OnSwitch(kDown, true, 3100));
  CHECK(h.tools.OnSwitch(kDown, false, 3150));
  CHECK(steps == std::vector<int>{1, -1});
  notice = h.tools.Notice().At(3200);
  CHECK(notice.kind == tools::Notice::Kind::Volume);
  CHECK(notice.lines[1] == "-");

  // The tools open over it, and then the buttons are theirs.
  CHECK(h.Press(kEnter));
  CHECK(h.tools.Notice().At(3300).kind == tools::Notice::Kind::None);
  CHECK(h.Press(kUp));
  CHECK(steps.size() == 2);
  CHECK(h.Press(kEscape));
  CHECK(h.tools.Notice().At(9000).kind == tools::Notice::Kind::CoinDoor);

  // Closed: gone.
  h.tools.OnSwitch(kDoor, true, 10000);
  CHECK(h.tools.Notice().At(10000).kind == tools::Notice::Kind::None);
}

namespace
{
std::string ReadFile(const fs::path& path)
{
  std::ifstream in(path);
  std::stringstream text;
  text << in.rdbuf();
  return text.str();
}
}  // namespace

TEST_CASE("VPX: the operator changes a game adjustment from the coin door, and it is kept in state/")
{
  static int counter = 0;
  const fs::path root =
      fs::temp_directory_path() /
      ("ppuc_vpx_tools_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "_" +
       std::to_string(counter++));
  const fs::path game = root / "demo";
  fs::create_directories(game / "rules");
  fs::create_directories(game / "scoreboard");
  fs::create_directories(game / "state");
  std::ofstream(game / "game.yaml") << R"(emGame:
  enabled: true
  freePlay: true
  ballsPerGame: 3
  ballCount: 1
  maxPlayers: 1
  startSwitch: 13
  trough: {switches: [32], kickCoil: 1}
)";
  // The rules define an adjustment, and keep in machine memory what they
  // heard: the change, and every coin door ENTER they were given.
  std::ofstream(game / "rules" / "rules.lua") << R"(
ppuc.defineAdjustment{name = "bounty_time", label = "Bounty time", default = 10, min = 5, max = 30, step = 5, unit = "s"}
local enters = 0
function ppuc.onAdjustmentChanged(name, value)
  if name == "bounty_time" then ppuc.nvSet("heard", value) end
end
function ppuc.onSwitchChanged(number, state)
  if number == 8 and state == 1 then
    enters = enters + 1
    ppuc.nvSet("enters", enters)
  end
end
)";
  std::ofstream(game / "scoreboard" / "scoreboard.yaml") << R"(scoreboard:
  size: [1920, 1080]
  font: font.ttf
  fields:
    - {type: text, text: "Ball {ball}", x: 960, y: 900, size: 60}
)";

  {
    VpxGameController controller;
    controller.SetGameFolder(game.string());
    controller.SetGameName("dh_lx2");
    controller.SetToolsScreen(true);
    controller.SetSwitch(kDoor, true);  // the table starts with the door shut
    uint64_t nowMs = 100'000;
    std::string error;
    REQUIRE_MESSAGE(controller.RunWithoutThread(&error, [&nowMs] { return nowMs; }), error);
    REQUIRE(controller.ToolsAvailable());
    const auto press = [&](int number)
    {
      controller.SetSwitch(number, true);
      ++nowMs;
      controller.TickForTest();
      controller.SetSwitch(number, false);
      ++nowMs;
      controller.TickForTest();
    };
    press(kEnter);  // door shut: the game's
    CHECK_FALSE(controller.ToolsFeed().IsOpen());

    controller.SetSwitch(kDoor, false);  // END: the door opens
    press(kEnter);
    REQUIRE(controller.ToolsFeed().IsOpen());
    press(kEnter);  // Adjustments

    // Down to Bounty time, after PPUC's own.
    uint64_t version = 0;
    bool open = false;
    tools::Page page;
    controller.ToolsFeed().ReadIfNewer(&version, &open, &page);
    int row = -1;
    for (size_t i = 0; i < page.rows.size(); ++i)
    {
      if (page.rows[i].label == "Game: Bounty time")
      {
        row = static_cast<int>(i);
      }
    }
    REQUIRE(row >= 0);
    for (int i = 0; i < row; ++i)
    {
      press(kDown);
    }
    press(kEnter);
    press(kUp);
    press(kUp);
    press(kEnter);
    press(kEscape);
    press(kEscape);
    CHECK_FALSE(controller.ToolsFeed().IsOpen());
    controller.Stop();
  }

  const std::string saved = ReadFile(game / "state" / "adjustments.txt");
  CHECK(saved.find("bounty_time = 20") != std::string::npos);
  // The rules heard the change, and only the one ENTER pressed with the door
  // shut: the four the tools had never reached them.
  const std::string memory = ReadFile(game / "state" / "memory.txt");
  CHECK(memory.find("heard = 20") != std::string::npos);
  CHECK(memory.find("enters = 1") != std::string::npos);
  std::error_code ec;
  fs::remove_all(root, ec);
}
