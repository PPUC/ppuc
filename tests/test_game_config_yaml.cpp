// Tests for the emGame cross-checks in GameConfigYaml.cpp: a role that names a
// device the machine does not have fails at startup.

#include <filesystem>
#include <fstream>
#include <string>

#include "doctest.h"
#include "game/GameConfigYaml.h"

namespace fs = std::filesystem;

namespace
{

// A WPC machine with no ROM: trough, start button and ball release, and the
// game-on solenoid 31, which has no pwmOutput because it is the boards' own
// high-power gate rather than a winding.
std::string Machine(const std::string& gameOnCoil, const std::string& gameOnSolenoid = "31")
{
  return "gameOnSolenoid: " + gameOnSolenoid + "\n" +
         "switches:\n"
         "  - {number: 13, board: 1, port: 1}\n"
         "  - {number: 32, board: 1, port: 2}\n"
         "pwmOutput:\n"
         "  - {number: 1, board: 1, port: 3, type: coil}\n"
         "emGame:\n"
         "  enabled: true\n"
         "  ballsPerGame: 3\n"
         "  ballCount: 1\n"
         "  maxPlayers: 1\n"
         "  startSwitch: 13\n"
         "  gameOnCoil: " +
         gameOnCoil +
         "\n"
         "  trough: {switches: [32], kickCoil: 1}\n";
}

bool Load(const std::string& yaml, GameConfig* pConfig, std::string* pError)
{
  const fs::path path = fs::temp_directory_path() / "ppuc_test_game_config.yaml";
  {
    std::ofstream out(path);
    out << yaml;
  }
  const bool ok = LoadGameConfigFromYaml(path.string(), pConfig, pError);
  fs::remove(path);
  return ok;
}

}  // namespace

TEST_CASE("emGame.gameOnCoil may be the machine's game-on solenoid without a pwmOutput")
{
  GameConfig config;
  std::string error;
  REQUIRE_MESSAGE(Load(Machine("31"), &config, &error), error);
  CHECK(config.enabled);
  CHECK(config.gameOnCoil == 31);
}

TEST_CASE("emGame.gameOnCoil still fails for a coil the machine does not have")
{
  GameConfig config;
  std::string error;
  CHECK_FALSE(Load(Machine("30"), &config, &error));
  CHECK(error.find("emGame.gameOnCoil references coil 30") != std::string::npos);
}

TEST_CASE("a game-on solenoid of 0 declares no coil 0")
{
  GameConfig config;
  std::string error;
  REQUIRE_MESSAGE(Load(Machine("0", "0"), &config, &error), error);
  CHECK(config.gameOnCoil == 0);
}

TEST_CASE("an output of a GI string is no coil of the game")
{
  std::string yaml = Machine("30");
  const std::string coil = "  - {number: 1, board: 1, port: 3, type: coil}\n";
  yaml.replace(yaml.find(coil), coil.size(), coil + "  - {number: 30, board: 1, port: 4, type: gi}\n");
  GameConfig config;
  std::string error;
  CHECK_FALSE(Load(yaml, &config, &error));
  CHECK(error.find("emGame.gameOnCoil references coil 30") != std::string::npos);
}

TEST_CASE("the coils the boards fire from a switch are the ones whose fast-flip the rules may switch")
{
  std::string yaml = Machine("31");
  const std::string coil = "  - {number: 1, board: 1, port: 3, type: coil}\n";
  yaml.replace(yaml.find(coil), coil.size(),
               coil + "  - {number: 11, board: 1, port: 4, type: coil, fastFlipSwitch: 63}\n");
  GameConfig config;
  std::string error;
  REQUIRE_MESSAGE(Load(yaml, &config, &error), error);
  CHECK(config.fastFlipCoilsKnown);
  CHECK(config.fastFlipCoils == std::vector<int>{11});
}

// ---- game.yaml ----------------------------------------------------------------

namespace
{
class GameDir
{
 public:
  GameDir()
  {
    static int counter = 0;
    m_path = fs::temp_directory_path() / ("ppuc_game_yaml_" + std::to_string(counter++));
    fs::remove_all(m_path);
    fs::create_directories(m_path);
  }
  ~GameDir()
  {
    std::error_code ec;
    fs::remove_all(m_path, ec);
  }
  std::string Write(const char* name, const std::string& text) const
  {
    std::ofstream(m_path / name) << text;
    return (m_path / name).string();
  }
  std::string Path(const char* name) const { return (m_path / name).string(); }

 private:
  fs::path m_path;
};

const char* kWiring =
    "gameOnSolenoid: 31\n"
    "switches:\n"
    "  - {number: 13, board: 1, port: 1}\n"
    "  - {number: 32, board: 1, port: 2}\n"
    "pwmOutput:\n"
    "  - {number: 1, board: 1, port: 3, type: coil}\n";

const char* kGame =
    "emGame:\n"
    "  startSwitch: 13\n"
    "  gameOnCoil: 31\n"
    "  trough: {switches: [32], kickCoil: 1}\n"
    "tilt:\n"
    "  switches: [13]\n";
}  // namespace

TEST_CASE("game.yaml beside io-boards.yaml is the game")
{
  GameDir dir;
  const std::string wiring = dir.Write("io-boards.yaml", kWiring);
  dir.Write("game.yaml", kGame);
  CHECK(GameYamlBeside(wiring) == dir.Path("game.yaml"));

  GameDefinition definition;
  std::string error;
  REQUIRE_MESSAGE(LoadGameDefinition(GameYamlBeside(wiring), wiring, true, &definition, &error), error);
  CHECK(definition.source == dir.Path("game.yaml"));
  CHECK(definition.game.enabled);
  CHECK(definition.game.startSwitch == 13);
  CHECK(definition.tilt.switches == std::vector<int>{13});
}

TEST_CASE("a game folder from before game.yaml still loads from io-boards.yaml")
{
  GameDir dir;
  const std::string wiring = dir.Write("io-boards.yaml", std::string(kWiring) + kGame);
  GameDefinition definition;
  std::string error;
  REQUIRE_MESSAGE(LoadGameDefinition(GameYamlBeside(wiring), wiring, true, &definition, &error), error);
  CHECK(definition.source == wiring);
  CHECK(definition.game.trough.kickCoil == 1);
}

TEST_CASE("the same block in game.yaml and io-boards.yaml is refused")
{
  GameDir dir;
  const std::string wiring = dir.Write("io-boards.yaml", std::string(kWiring) + "tilt:\n  switches: [13]\n");
  dir.Write("game.yaml", kGame);
  GameDefinition definition;
  std::string error;
  CHECK_FALSE(LoadGameDefinition(GameYamlBeside(wiring), wiring, true, &definition, &error));
  CHECK(error.find("tilt: is in both") != std::string::npos);
}

TEST_CASE("game.yaml is checked against the wiring when there is one, and taken as given when not")
{
  GameDir dir;
  const std::string game = dir.Write("game.yaml", std::string(kGame) + "  slamSwitches: [99]\n");
  GameDefinition definition;
  std::string error;

  // A simulator: no machine file, no check.
  REQUIRE_MESSAGE(LoadGameDefinition(game, "", true, &definition, &error), error);
  CHECK(definition.tilt.slamSwitches == std::vector<int>{99});

  // A cabinet: switch 99 is not wired.
  const std::string wiring = dir.Write("io-boards.yaml", kWiring);
  CHECK_FALSE(LoadGameDefinition(game, wiring, true, &definition, &error));
  CHECK(error.find("tilt.slamSwitches references switch 99") != std::string::npos);
  CHECK(error.find("game.yaml") != std::string::npos);
}

TEST_CASE("a ROM game reads tilt and ball save but not emGame, and no file is no error")
{
  GameDir dir;
  const std::string game = dir.Write("game.yaml", kGame);
  GameDefinition definition;
  std::string error;
  REQUIRE(LoadGameDefinition(game, "", false, &definition, &error));
  CHECK_FALSE(definition.game.enabled);
  CHECK(definition.tilt.switches == std::vector<int>{13});

  REQUIRE(LoadGameDefinition(dir.Path("missing.yaml"), "", true, &definition, &error));
  CHECK(definition.source.empty());
  CHECK_FALSE(definition.game.enabled);
}
