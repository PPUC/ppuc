#pragma once

#include <string>
#include <vector>

// Where the devices are on the playfield picture, for the switch, coil, lamp
// and flasher tests: playfield/playfield.yaml of the game folder, which the
// config tool writes beside playfield/playfield.png when the game has a
// playfield picture (a VPX table's, or one placed by hand).
//
//   picture: playfield.png
//   switches:
//     - { number: 15, x: 0.94, y: 0.12, description: Shooter Lane }
//   lamps: [...]
//   flashers: [...]
//   coils: [...]
//
// x runs from the left edge to the right, y from the flipper end (0) to the
// top (1): on the upright picture a device is at (x, 1 - y). A number may be
// in a list more than once (a lamp of two LEDs).
//
// Depends on yaml-cpp, not on SDL: the tests read it without a screen.
namespace PlayfieldMap
{

enum class Kind
{
  Switch,
  Lamp,
  Flasher,
  Coil,
};

struct Spot
{
  Kind kind = Kind::Switch;
  int number = 0;
  float x = 0.0f;
  float y = 0.0f;
  std::string description;
};

struct Map
{
  // The picture's file, absolute; empty when there is none.
  std::string picture;
  std::vector<Spot> spots;

  bool Empty() const { return picture.empty() || spots.empty(); }
  // Every spot of the kind with the number.
  std::vector<const Spot*> Find(Kind kind, int number) const;
  bool Has(Kind kind) const;
};

// Reads <gameFolder>/playfield/playfield.yaml. A missing file is no error:
// an empty map and true. A file that cannot be read gives false and pError.
bool Load(const std::string& gameFolder, Map* pMap, std::string* pError);

// Where a spot is on the picture, as a fraction of it from its top left.
inline float PictureX(const Spot& spot) { return spot.x; }
inline float PictureY(const Spot& spot) { return 1.0f - spot.y; }

}  // namespace PlayfieldMap
