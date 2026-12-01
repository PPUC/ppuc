#pragma once

#include <string>
#include <vector>

#include "GameConfig.h"
#include "PlayfieldAssist.h"

// Parses the `emGame:` block of a game's io-boards.yaml into a GameConfig.
//
// Deliberately host-side. libppuc's validator ignores keys it does not name, so
// this needs no libppuc change, no SHA pin bump and no config-tool release to
// ship -- the schema is defined here, in one place, and can be promoted into
// libppuc's validator later once it has settled against a real machine.

// Every device number the machine declares. Collected from the same YAML
// document rather than from libppuc, because libppuc only populates its device
// lists during Connect() -- and the tilt inhibit switch has to be handed to it
// before that.
struct MachineDevices
{
  // False when there is no machine file to check against: in a simulator the
  // game's numbers are taken as given.
  bool known = true;
  std::vector<int> switches;
  std::vector<int> coils;
  std::vector<int> lamps;
  // Coils the boards fire from their own switch (a pwmOutput's fastFlipSwitch).
  std::vector<int> fastFlipCoils;
};

// Returns false and fills *pError when the block is present but wrong. Returns
// true with pConfig->enabled == false when there is no `emGame:` block at all,
// which is the normal case for a ROM game.
//
// The cross-reference checks are the point of this function: they turn the worst
// electro-mechanical failure mode -- "I press start and nothing happens" -- into
// a startup error that names the switch number and the file position.
bool LoadGameConfigFromYaml(const std::string& path, GameConfig* pConfig, std::string* pError);

// Reads the top-level `tilt:` and `ballSave:` blocks.
//
// Deliberately NOT under `emGame:`: tilt warnings and ball save work under both
// engines, and giving an early-electronic ROM these features is a large part of
// why they exist. A ROM game carrying an `emGame:` block would be nonsense.
bool LoadPlayfieldAssistFromYaml(const std::string& path, TiltAssistConfig* pTilt, BallSaveConfig* pBallSave,
                                 std::string* pError);

// ---- game.yaml --------------------------------------------------------------
//
// The game's own definition -- emGame:, tilt:, ballSave: -- lives in game.yaml
// in the game folder, apart from the machine's wiring in io-boards.yaml. The
// game is then the same file on a cabinet and in a simulator; only the machine
// file differs, and a simulator has none.
//
// Before game.yaml, the blocks lived in io-boards.yaml. That still loads, so
// existing game folders keep working.

struct GameDefinition
{
  GameConfig game;  // enabled == false: no emGame:, or not asked for
  TiltAssistConfig tilt;
  BallSaveConfig ballSave;
  // The file the definition came from, for messages. Empty when there is none.
  std::string source;
};

// game.yaml beside a machine's io-boards.yaml. Empty for an empty path.
std::string GameYamlBeside(const std::string& ioBoardsYaml);

// Reads the game from `gameYaml` when that file exists, else from the blocks
// in `ioBoardsYaml`. Device numbers are checked against `ioBoardsYaml` when it
// exists, and taken as given when it does not. `loadGame` false skips emGame:
// (a ROM game). The same block in both files is an error: one place for the
// game, or nobody can tell which one runs. Neither file is not an error.
bool LoadGameDefinition(const std::string& gameYaml, const std::string& ioBoardsYaml, bool loadGame,
                        GameDefinition* pDefinition, std::string* pError);
