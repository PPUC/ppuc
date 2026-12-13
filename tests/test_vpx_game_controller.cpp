// Tests for VpxGameController: a ROM-less game as a VPX table polls it.
//
// What a table relies on: the switches it set before Run are the machine's
// starting position, Changed* lists report every edge once, GI strings are
// numbered from 0 as VPinMAME numbers them, and the game-on solenoid -- the
// flipper enable of WPC fast flips -- drops while the game holds its tilt
// inhibit.

#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "AltSoundCommand.h"
#include "doctest.h"
#include "game/GameCore.h"
#include "vpxplugin/VpxGameController.h"

namespace
{
namespace fs = std::filesystem;

const char* kGameYaml = R"(emGame:
  enabled: true
  freePlay: true
  ballsPerGame: 3
  ballCount: 1
  maxPlayers: 1
  startSwitch: 13
  gameOnCoil: 31
  trough: {switches: [32], kickCoil: 1}
)";

class Games
{
 public:
  Games()
  {
    static int counter = 0;
    m_root = fs::temp_directory_path() /
             ("ppuc_vpx_games_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "_" +
              std::to_string(counter++));
    fs::create_directories(m_root / "demo" / "rules");
    std::ofstream(m_root / "demo" / "game.yaml") << kGameYaml;
    std::ofstream(m_root / "demo" / "rules" / "rules.lua") << "-- no rules\n";
  }
  ~Games()
  {
    std::error_code ec;
    fs::remove_all(m_root, ec);
  }
  std::string Root() const { return m_root.string(); }
  fs::path Demo() const { return m_root / "demo"; }
  void WriteScoreboard(const std::string& yaml) const
  {
    fs::create_directories(Demo() / "scoreboard");
    std::ofstream(Demo() / "scoreboard" / "scoreboard.yaml") << yaml;
  }

 private:
  fs::path m_root;
};

struct Harness
{
  Games games;
  VpxGameController game;
  uint64_t nowMs = 100'000;

  Harness()
  {
    game.SetSearchFolders({"/does/not/exist", games.Root()});
    game.SetGameName("demo");
  }

  void Start()
  {
    std::string error;
    REQUIRE_MESSAGE(game.RunWithoutThread(&error, [this] { return nowMs; }), error);
  }

  void Advance(int ms)
  {
    for (int i = 0; i < ms; ++i)
    {
      ++nowMs;
      game.TickForTest();
    }
  }

  static bool Has(const std::vector<VpxGameController::Change>& changes, int number, int value)
  {
    for (const auto& change : changes)
    {
      if (change.number == number && change.value == value)
      {
        return true;
      }
    }
    return false;
  }
};
}  // namespace

TEST_CASE("the game folder is the first search folder with a game.yaml")
{
  Harness h;
  CHECK(h.game.FindGameFolder() == (fs::path(h.games.Root()) / "demo").string());
  h.game.SetGameName("missing");
  CHECK(h.game.FindGameFolder().empty());
  std::string error;
  CHECK_FALSE(h.game.Run(&error));
  CHECK(error.find("no game folder 'missing'") != std::string::npos);
}

TEST_CASE("switches set before Run are the machine's starting position")
{
  Harness h;
  h.game.SetSwitch(32, true);  // the ball in the trough, set by the table's init
  h.Start();
  h.Advance(600);
  h.game.SetSwitch(13, true);
  h.Advance(5);
  h.game.SetSwitch(13, false);
  h.Advance(50);
  REQUIRE(h.game.GetSwitch(32));
  CHECK_FALSE(h.game.GetSwitch(13));
  // The game started: high power (the game-on solenoid) is on.
  CHECK(h.game.GetSolenoid(31));
  CHECK(Harness::Has(h.game.TakeChangedSolenoids(), 31, 1));
  CHECK(h.game.TakeChangedSolenoids().empty());  // reported once
}

TEST_CASE("a pulse between two polls is reported as both edges")
{
  Harness h;
  h.Start();
  h.game.DriveSolenoid(5, 1);
  h.game.DriveSolenoid(5, 0);
  const auto changes = h.game.TakeChangedSolenoids();
  REQUIRE(changes.size() == 2);
  CHECK(changes[0].number == 5);
  CHECK(changes[0].value == 1);
  CHECK(changes[1].value == 0);
  CHECK_FALSE(h.game.GetSolenoid(5));
}

TEST_CASE("an output that is set to what it already is, or off before it was ever on, is no change")
{
  Harness h;
  h.Start();
  h.game.TakeChangedLamps();
  h.game.SetLamp(40, 0);
  CHECK(h.game.TakeChangedLamps().empty());
  h.game.SetLamp(40, 1);
  h.game.SetLamp(40, 1);
  CHECK(h.game.TakeChangedLamps().size() == 1);
  CHECK(h.game.GetLamp(40));
}

TEST_CASE("GI strings are numbered from 0 for the table, as VPinMAME numbers them")
{
  Harness h;
  h.Start();
  h.game.TakeChangedGIStrings();
  h.game.SetGi(1, 8);  // PPUC's first string
  h.game.SetGi(5, 3);
  CHECK(h.game.GetGIString(0) == 8);
  CHECK(h.game.GetGIString(4) == 3);
  const auto changes = h.game.TakeChangedGIStrings();
  CHECK(Harness::Has(changes, 0, 8));
  CHECK(Harness::Has(changes, 4, 3));
}

TEST_CASE("the tilt inhibit drops the game-on solenoid, so fast flips die, and lifting it restores it")
{
  Harness h;
  h.Start();
  h.game.DriveSolenoid(31, 1);
  CHECK(h.game.GetSolenoid(31));

  h.game.SetTiltInhibit(250, 1);
  CHECK_FALSE(h.game.GetSolenoid(31));
  h.game.DriveSolenoid(31, 1);  // the game keeps high power on
  CHECK_FALSE(h.game.GetSolenoid(31));

  h.game.SetTiltInhibit(250, 0);
  CHECK(h.game.GetSolenoid(31));
  const auto changes = h.game.TakeChangedSolenoids();
  REQUIRE(changes.size() == 3);
  CHECK(changes[1].value == 0);
  CHECK(changes[2].value == 1);
}

TEST_CASE("the table reads which coils' fast-flip the rules switched off")
{
  // How the table hears that its jets are to be dead.
  Harness h;
  h.Start();
  CHECK(h.game.GetFastFlip(11));
  h.game.SetFastFlip(11, 0);
  CHECK_FALSE(h.game.GetFastFlip(11));
  CHECK(h.game.GetFastFlip(12));
  h.game.SetFastFlip(11, 1);
  CHECK(h.game.GetFastFlip(11));
}

TEST_CASE("the table reads the colors the rules gave its inserts")
{
  // How Trinity's Contraband turns red and green in VPX.
  Harness h;
  h.Start();
  CHECK(h.game.GetLampColor(48) == VpxGameController::kLampColorConfigured);
  CHECK(h.game.TakeChangedLampColors().empty());

  CHECK(h.game.SetLampColor(48, false, 0xFF0000));
  // VBScript's RGB(255, 0, 0): red in the low byte.
  CHECK(h.game.GetLampColor(48) == 0x0000FF);
  h.game.SetLampColor(48, false, 0x00FF00);
  h.game.SetLampColor(48, false, 0x102030);
  // Only the latest color of a lamp, once.
  auto changes = h.game.TakeChangedLampColors();
  REQUIRE(changes.size() == 1);
  CHECK(changes[0].number == 48);
  CHECK(changes[0].value == 0x302010);
  CHECK(h.game.TakeChangedLampColors().empty());

  // The same color again is no change; the configured one is.
  h.game.SetLampColor(48, false, 0x102030);
  CHECK(h.game.TakeChangedLampColors().empty());
  h.game.SetLampColor(48, true, 0);
  changes = h.game.TakeChangedLampColors();
  REQUIRE(changes.size() == 1);
  CHECK(changes[0].value == VpxGameController::kLampColorConfigured);
  CHECK(h.game.GetLampColor(48) == VpxGameController::kLampColorConfigured);
  // Configured where nothing was set changes nothing.
  h.game.SetLampColor(47, true, 0);
  CHECK(h.game.TakeChangedLampColors().empty());
}

TEST_CASE("the table reads the GI colors of the rules' color programs")
{
  Harness h;
  h.Start();
  // Numbered as GIString: 0 is string 1.
  CHECK(h.game.GetGIColor(0) == VpxGameController::kLampColorConfigured);
  CHECK(h.game.TakeChangedGIColors().empty());

  CHECK(h.game.SetGiProgram(1, {0xFF3000}, "static", 0));
  CHECK(h.game.GetGIColor(0) == 0x0030FF);  // RGB(255, 48, 0)
  auto changes = h.game.TakeChangedGIColors();
  REQUIRE(changes.size() == 1);
  CHECK(changes[0].number == 0);
  CHECK(changes[0].value == 0x0030FF);
  CHECK(h.game.TakeChangedGIColors().empty());

  // A cycle shows its first color for a period; an hour is longer than this
  // test runs.
  CHECK(h.game.SetGiProgram(5, {0x0000FF, 0x00FF00}, "cycle", 60000));
  CHECK(h.game.GetGIColor(4) == 0xFF0000);  // RGB(0, 0, 255)
  // One color, or no period, is static.
  CHECK(h.game.SetGiProgram(2, {0x00FF00, 0xFF0000}, "fade", 0));
  CHECK(h.game.GetGIColor(1) == 0x00FF00);
  changes = h.game.TakeChangedGIColors();
  REQUIRE(changes.size() == 2);
  CHECK(changes[0].number == 1);
  CHECK(changes[1].number == 4);

  // "default" and no colors give the table its own colors back.
  CHECK(h.game.SetGiProgram(1, {}, "default", 0));
  CHECK(h.game.SetGiProgram(5, {}, "static", 0));
  changes = h.game.TakeChangedGIColors();
  REQUIRE(changes.size() == 2);
  CHECK(changes[0].value == VpxGameController::kLampColorConfigured);
  CHECK(changes[1].value == VpxGameController::kLampColorConfigured);
  CHECK_FALSE(h.game.SetGiProgram(6, {0xFF0000}, "static", 0));
}

TEST_CASE("DMD frames arrive as linear luminance with a growing id")
{
  Harness h;
  h.Start();
  std::vector<float> frame;
  const unsigned int before = h.game.CopyDmdFrame(frame);
  CHECK(frame.size() == 128u * 32u);

  std::vector<uint8_t> dots(128 * 32, 0);
  dots[0] = 15;
  dots[1] = 5;
  h.game.OnDmdFrame(dots.data(), 4, 128, 32);
  const unsigned int after = h.game.CopyDmdFrame(frame);
  CHECK(after == before + 1);
  CHECK(frame[0] == doctest::Approx(1.0f));
  CHECK(frame[1] == doctest::Approx(5.0f / 15.0f));

  // A frame of another size is not this display's.
  h.game.OnDmdFrame(dots.data(), 4, 64, 16);
  CHECK(h.game.CopyDmdFrame(frame) == after);
}

// ---- Side-loading -------------------------------------------------------------

#include "vpxplugin/SideLoad.h"

TEST_CASE("the side-load file is named after the table")
{
  CHECK(SideLoadFileFor("/tables/Dirty Harry (Williams 1995) v2.20.vpx") ==
        "/tables/Dirty Harry (Williams 1995) v2.20.ppuc.yaml");
  CHECK(SideLoadFileFor("").empty());
}

TEST_CASE("a side-load file names a game folder anywhere, relative to itself")
{
  Games games;
  const fs::path tables = fs::path(games.Root()) / "tables";
  fs::create_directories(tables);
  const std::string file = (tables / "table.ppuc.yaml").string();

  std::ofstream(file) << "game: ../demo\nrom: dh_lx2\n";
  SideLoad sideLoad;
  std::string error;
  REQUIRE_MESSAGE(LoadSideLoad(file, &sideLoad, &error), error);
  CHECK(fs::equivalent(sideLoad.gameFolder, fs::path(games.Root()) / "demo"));
  CHECK(sideLoad.rom == "dh_lx2");
  CHECK(sideLoad.file == file);

  std::ofstream(file) << "game: " << (fs::path(games.Root()) / "demo").string() << "\n";
  REQUIRE_MESSAGE(LoadSideLoad(file, &sideLoad, &error), error);
  CHECK(sideLoad.rom.empty());
}

TEST_CASE("a side-load file without a usable game folder is refused")
{
  Games games;
  const std::string file = (fs::path(games.Root()) / "table.ppuc.yaml").string();
  SideLoad sideLoad;
  std::string error;

  std::ofstream(file) << "rom: dh_lx2\n";
  CHECK_FALSE(LoadSideLoad(file, &sideLoad, &error));
  CHECK(error.find("`game:` must name the game folder") != std::string::npos);

  std::ofstream(file) << "game: nowhere\n";
  CHECK_FALSE(LoadSideLoad(file, &sideLoad, &error));
  CHECK(error.find("has no game.yaml") != std::string::npos);

  std::ofstream(file) << "game: [unclosed\n";
  CHECK_FALSE(LoadSideLoad(file, &sideLoad, &error));
}

TEST_CASE("a side-load file maps table switches to the game's")
{
  Games games;
  const std::string file = (fs::path(games.Root()) / "table.ppuc.yaml").string();
  SideLoad sideLoad;
  std::string error;

  std::ofstream(file) << "game: demo\nswitchMap: 112:11, 114:12\n";
  REQUIRE_MESSAGE(LoadSideLoad(file, &sideLoad, &error), error);
  CHECK(sideLoad.switchMap == std::map<int, int>{{112, 11}, {114, 12}});

  std::ofstream(file) << "game: demo\n";
  REQUIRE_MESSAGE(LoadSideLoad(file, &sideLoad, &error), error);
  CHECK(sideLoad.switchMap.empty());

  for (const char* bad : {"112", "112:x", "112:11:3", "0:11", "112:-1"})
  {
    std::ofstream(file) << "game: demo\nswitchMap: " << bad << "\n";
    CHECK_FALSE(LoadSideLoad(file, &sideLoad, &error));
    CHECK(error.find("switchMap") != std::string::npos);
  }
}

TEST_CASE("modulated outputs: a table with UseVPMModSol gets solenoids, lamps and GI as 0-255")
{
  Harness h;
  h.Start();
  h.game.DriveSolenoid(4, 1);
  h.game.DriveSolenoid(4, 0);
  h.game.SetLamp(11, 1);
  auto sol = h.game.TakeChangedSolenoids();
  CHECK(Harness::Has(sol, 4, 1));
  CHECK(Harness::Has(sol, 4, 0));
  CHECK(Harness::Has(h.game.TakeChangedLamps(), 11, 1));

  h.game.SetOutputMode(1);  // modulated solenoids
  h.game.DriveSolenoid(4, 1);
  h.game.DriveSolenoid(4, 0);
  h.game.SetLamp(11, 0);
  sol = h.game.TakeChangedSolenoids();
  CHECK(Harness::Has(sol, 4, 255));
  CHECK(Harness::Has(sol, 4, 0));
  CHECK(Harness::Has(h.game.TakeChangedLamps(), 11, 0));

  h.game.SetOutputMode(2);  // physical outputs
  h.game.SetLamp(11, 1);
  CHECK(Harness::Has(h.game.TakeChangedLamps(), 11, 255));
  h.game.DriveSolenoid(3, 1);
  CHECK(Harness::Has(h.game.TakeChangedSolenoids(), 3, 255));
  CHECK(h.game.GetSolenoid(3));
}

TEST_CASE("a mapped table switch reaches the game under the game's number")
{
  Harness h;
  h.game.SetSwitchMap({{112, 11}});
  h.game.SetSwitch(112, true);
  CHECK(h.game.GetSwitch(11));
  CHECK(h.game.GetSwitch(112));
  CHECK_FALSE(h.game.GetSwitch(114));
}

TEST_CASE("a side-loaded game folder wins over the search, whatever the game name")
{
  Harness h;
  h.game.SetGameName("dh_lx2");  // the ROM the table asks for
  CHECK(h.game.FindGameFolder().empty());
  h.game.SetGameFolder((fs::path(h.games.Root()) / "demo").string());
  CHECK(h.game.FindGameFolder() == (fs::path(h.games.Root()) / "demo").string());
  h.Start();
  CHECK(h.game.GetGameName() == "dh_lx2");
}

TEST_CASE("a game folder's scoreboard is loaded and the game feeds it")
{
  Harness h;
  h.games.WriteScoreboard(R"(scoreboard:
  size: [1920, 1080]
  font: font.ttf
  fields:
    - {type: text, text: "Ball {ball}", x: 960, y: 900, size: 60}
)");
  h.game.SetSwitch(32, true);
  h.Start();
  REQUIRE(h.game.HasScoreboard());
  CHECK(h.game.ScoreboardLayout().width == 1920);
  CHECK(h.game.ScoreboardLayout().fields.size() == 1);
  CHECK(h.game.ScoreboardFolder() == (h.games.Demo() / "scoreboard").string());

  h.Advance(600);
  h.game.SetSwitch(13, true);
  h.Advance(5);
  h.game.SetSwitch(13, false);
  h.Advance(50);
  scoreboard::Snapshot snapshot;
  REQUIRE(h.game.ScoreboardFeed().ReadIfNewer(UINT64_MAX, &snapshot));
  CHECK(snapshot.facts.inGame);
  CHECK(snapshot.facts.ball == 1);
}

TEST_CASE("without a scoreboard, or with a broken one, the game plays without it")
{
  {
    Harness h;
    h.Start();
    CHECK_FALSE(h.game.HasScoreboard());
  }
  Harness h;
  std::vector<std::string> errors;
  VpxGameController logged(
      [&errors](bool error, const std::string& message)
      {
        if (error)
        {
          errors.push_back(message);
        }
      });
  logged.SetSearchFolders({h.games.Root()});
  logged.SetGameName("demo");
  h.games.WriteScoreboard("scoreboard: [not, a, layout\n");
  std::string error;
  REQUIRE_MESSAGE(logged.RunWithoutThread(&error, [] { return uint64_t{100'000}; }), error);
  CHECK_FALSE(logged.HasScoreboard());
  REQUIRE(errors.size() == 1);
  CHECK(errors[0].find("Scoreboard not loaded") != std::string::npos);
}

TEST_CASE("without a scoreboard the game's facts still reach the feed, for a B2S's score displays")
{
  Harness h;
  h.Start();
  REQUIRE_FALSE(h.game.HasScoreboard());
  h.Advance(50);
  scoreboard::Snapshot snapshot;
  REQUIRE(h.game.ScoreboardFeed().ReadIfNewer(0, &snapshot));
  CHECK(snapshot.facts.hasGame);
  CHECK(snapshot.facts.playerVars.empty());
}

TEST_CASE("a side-load file names the sound board the AltSound pack was recorded from")
{
  Games games;
  const std::string file = (fs::path(games.Root()) / "table.ppuc.yaml").string();
  SideLoad sideLoad;
  std::string error;

  std::ofstream(file) << "game: demo\n";
  REQUIRE_MESSAGE(LoadSideLoad(file, &sideLoad, &error), error);
  CHECK(sideLoad.altsoundHardware == AltSoundCommand::kGenNone);

  std::ofstream(file) << "game: demo\naltsoundHardware: wpcs\n";
  REQUIRE_MESSAGE(LoadSideLoad(file, &sideLoad, &error), error);
  CHECK(sideLoad.altsoundHardware == AltSoundCommand::kGenWpcSecurity);

  std::ofstream(file) << "game: demo\naltsoundHardware: wpc2000\n";
  CHECK_FALSE(LoadSideLoad(file, &sideLoad, &error));
  CHECK(error.find("unknown altsoundHardware 'wpc2000'") != std::string::npos);
}

TEST_CASE("the rules' sound commands and PUP triggers reach the media, split as the ROM would")
{
  Harness h;
  std::ofstream(h.games.Demo() / "rules" / "rules.lua") << R"(
ppuc.soundCommand(0x03f2)
ppuc.soundCommand(0x0064, 1)
ppuc.pupTrigger("D", 502, 1)
ppuc.pupTrigger("F", 7, 1)
)";
  std::vector<std::pair<int, std::vector<uint32_t>>> sounds;
  std::vector<std::string> triggers;
  VpxGameController::Media media;
  media.soundBytes = [&](int board, const std::vector<uint32_t>& bytes) { sounds.emplace_back(board, bytes); };
  media.trigger = [&](char source, uint16_t id, uint8_t value)
  { triggers.push_back(std::string(1, source) + std::to_string(id) + "=" + std::to_string(value)); };
  h.game.SetMedia(media);
  h.game.SetSoundHardware(AltSoundCommand::kGenWpcSecurity);
  h.Start();
  h.Advance(5);

  // WPC-S writes every command as two bytes, high first.
  REQUIRE(sounds.size() == 2);
  CHECK(sounds[0].first == 0);
  CHECK(sounds[0].second == std::vector<uint32_t>{0x03, 0xf2});
  CHECK(sounds[1].first == 1);
  CHECK(sounds[1].second == std::vector<uint32_t>{0x00, 0x64});
  // 'F' is a board effect: a table has no boards.
  CHECK(triggers == std::vector<std::string>{"D502=1"});
}

TEST_CASE("without a media sink the rules' sound commands report failure")
{
  Harness h;
  std::ofstream(h.games.Demo() / "rules" / "rules.lua") << "sent = ppuc.soundCommand(0x03f2)\n"
                                                           "assert(sent == false, 'sent')\n";
  h.Start();
  h.Advance(1);
}


// ---- Custom mechs (cvpmMech) --------------------------------------------------

#include "vpxplugin/VpxMechs.h"

namespace
{
// T2's gun as its table sets it up: one solenoid (11), reverse at the ends,
// non-linear, 240 steps over 240/60 s; home 33 at 0-5, mark 32 at 98-105.
void AddT2Gun(VpxMechs& mechs, int number)
{
  mechs.Set(1, 11);
  mechs.Set(2, 0);
  mechs.Set(3, 240);
  mechs.Set(4, 240);
  mechs.Set(5, VpxMechs::kReverse | VpxMechs::kNonLinear);
  mechs.Set(10, 33);
  mechs.Set(11, 0);
  mechs.Set(12, 5);
  mechs.Set(20, 32);
  mechs.Set(21, 98);
  mechs.Set(22, 105);
  mechs.Set(0, number);
}
}  // namespace

TEST_CASE("a cvpmMech moves while its solenoid is on and sets its switches")
{
  VpxMechs mechs;
  AddT2Gun(mechs, 1);
  bool motor = false;
  std::map<int, bool> sw;
  auto update = [&](uint64_t ms) {
    mechs.Update(ms, [&](int n) { return n == 11 && motor; }, [&](int n, bool c) { sw[n] = c; });
  };
  update(0);
  CHECK(mechs.Get(1) == 0);
  CHECK(sw[33]);   // home
  CHECK_FALSE(sw[32]);

  motor = true;
  bool sawMark = false;
  uint64_t t = 0;
  for (; t < 4000; t += 10)
  {
    update(t);
    sawMark |= sw[32];
  }
  CHECK(sawMark);            // the mark passed on the way out
  CHECK_FALSE(sw[33]);       // and it left home
  CHECK(mechs.Get(1) > 200); // near the far end after about 4 s
  CHECK(mechs.Get(-1) > 0);  // moving

  for (; t < 8100; t += 10) update(t);
  CHECK(sw[33]);             // reversed and back home after about 8 s

  motor = false;
  const int pos = mechs.Get(1);
  for (; t < 9000; t += 10) update(t);
  CHECK(mechs.Get(1) == pos);  // stopped
  CHECK(mechs.Get(-1) == 0);
  CHECK(mechs.Get(2) == -1);   // no such mech
}

TEST_CASE("the controller moves a table's mech from the game's coil and the game sees its switches")
{
  Harness h;
  AddT2Gun(h.game.Mechs(), 1);
  h.Start();
  h.Advance(100);
  CHECK(h.game.GetSwitch(33));
  h.game.DriveSolenoid(11, 1);
  h.Advance(2500);
  CHECK_FALSE(h.game.GetSwitch(33));
  CHECK(h.game.Mechs().Get(1) > 0);
}
