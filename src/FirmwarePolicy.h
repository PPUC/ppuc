#pragma once

// Which firmware image a board may be given over the bus, and why not.
//
// One answer for ppuc-pinmame's update at startup and for ppuc-bus, the bus
// tool the config tool drives: the two must never disagree about what may be
// written to a board. Depends on the io-boards protocol header and the UF2
// file name rules only, not on libppuc, so ppuc_tests covers it without a bus.

#include <cstdint>
#include <string>

namespace firmware
{

// An image found in a firmware folder or chosen as a file, named
// <board type>-<major>.<minor>.<patch>[+<build id>].uf2 as the io-boards CI
// and ppuc's build name them.
struct Image
{
  std::string path;
  uint32_t ordinal = 0;
  std::string version;
  uint8_t boardType = 0;
  bool hasBuildId = false;
  uint32_t buildId = 0;
  bool found = false;
  // FindNewestImage(): the folder could not be opened at all.
  bool folderMissing = false;
};

// What a board said about itself (PPUCBoardVersion, without libppuc).
struct Board
{
  bool responded = false;
  uint8_t boardType = 0;
  uint32_t ordinal = 0;  // PPUCBoardVersion::FirmwareOrdinal()
  uint32_t buildId = 0;
};

// The ordinal of "x.y.z", as FirmwareOrdinal() counts; 0 when it is not one.
uint32_t OrdinalOf(const std::string& version);
std::string VersionOf(uint32_t ordinal);

// Whether this image should replace what the board is running.
//
// A higher version always wins - that is the rule for releases and it does not
// change. The rest exists because the firmware version is maintained by hand
// and does not move between snapshots: two materially different images
// routinely call themselves the same version, so version alone cannot answer
// the question for anything built between releases.
//
// Same version with a different build id counts as out of date, but only when
// explicitly allowed (allowDev). "Different" is not "newer", and without the
// opt-in a snapshot pointed at a machine running a release would quietly
// replace it. Going backwards needs allowDowngrade.
//
// A build id of zero means "not recorded" on either side and is never treated
// as a difference, or a locally built board would look perpetually out of
// date and be reflashed on every start.
bool IsOutOfDate(const Board& board, const Image& image, bool allowDev, bool allowDowngrade);

// Newest image for one board type in a folder.
//
// Matching on type is not tidiness: firmware is board-specific, and a folder
// holding images for several boards would otherwise hand every board
// whichever file happened to carry the highest version. The name before the
// version must be a board type the protocol knows; anything else is ignored
// rather than guessed at. Given a release and a snapshot of the same version,
// the snapshot wins: it is the more specific answer.
Image FindNewestImage(const char* folder, uint8_t boardType);

// One chosen file, by its name alone. found is false when the name does not
// parse in full or names no board type the protocol knows: the type decides
// which board the image may go to, and a misread type would flash the wrong
// hardware.
Image ImageFromFile(const std::string& path);

// Why this board type must not be flashed unless allowUnvalidated, or nullptr.
//
// Firmware for a board type nobody has run drives pins whose direction has
// only ever been read off a schematic. On this hardware that is not a
// misbehaving output, it is an output pushed into an input.
const char* BlockedReason(uint8_t boardType, bool allowUnvalidated);

struct Rules
{
  bool allowDowngrade = false;
  bool allowDev = false;
  bool allowUnvalidated = false;
};

enum class Decision
{
  Update,        // the image goes to the board
  NoAnswer,      // the board did not report a version: flash over USB
  NoImage,       // no image for its type
  OtherType,     // the image is for another board type
  UpToDate,      // the same version, and no build that differs
  OtherBuild,    // the same version, another build: needs allowDev
  BoardNewer,    // the board runs a newer version: needs allowDowngrade
  NotValidated,  // the type was never run on hardware: needs allowUnvalidated
};

// The name a tool reads ("update", "noAnswer", ...).
const char* DecisionName(Decision decision);

// What would happen to one board with this image. Update exactly when
// ppuc-pinmame, with the same allow flags, would flash it.
Decision Plan(const Board& board, const Image& image, const Rules& rules);

}  // namespace firmware
