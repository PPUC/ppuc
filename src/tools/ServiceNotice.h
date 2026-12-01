#pragma once

#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

// What a ROM-less game shows on its own while the coin door is open, while
// high power is off, and for a moment after the volume was changed with the
// coin door buttons -- as a WPC ROM does it: Dirty Harry blinks COIN DOOR OPEN,
// INTERLOCK DISABLES PLAYFIELD HIGH POWER and beeps, and shows VOLUME with the
// new level while UP or DOWN is pressed.
//
// The game's rules do nothing for it. The host tells this what the door, the
// game and the tools are doing; the scoreboard (ToolsCanvas::DrawNotice) and
// the DMD (DmdDefaultScreen::DrawNotice) draw what At() says, over whatever
// the game shows. A ROM has its own, so only a game without one uses this.
//
// The texts are English and translated where they are drawn (Translate): the
// language is the one the rules gave the scoreboard (`language`), the words
// the layout's own `translations:` when it has them, else PPUC's.
//
// Thread safe: the switch thread, the game thread and the drawing threads may
// all call it.
//
// Depends on nothing but the standard library.
namespace tools
{

struct Notice
{
  enum class Kind
  {
    None,
    // The coin door is open: COIN DOOR OPEN, HIGH POWER OFF, and how to open
    // the tools.
    CoinDoor,
    // A game is running and its game-on circuit is off, the door closed.
    HighPower,
    // The volume, for a moment after UP or DOWN.
    Volume,
  };

  Kind kind = Kind::None;
  // For a screen: the headline first. English, see ServiceNotice::Translate.
  std::vector<std::string> lines;
  // The same for a 128x32 DMD: shorter, at most 21 characters.
  std::vector<std::string> dmdLines;
  // Blinking: whether the headline is lit in this half of the blink.
  bool lit = true;

  bool operator==(const Notice& other) const
  {
    return kind == other.kind && lines == other.lines && dmdLines == other.dmdLines && lit == other.lit;
  }
  bool operator!=(const Notice& other) const { return !(*this == other); }
};

class ServiceNotice
{
 public:
  // Half a blink: lit, then dark, for this long each.
  static constexpr uint32_t kBlinkMs = 400;
  // How long the volume stays up after the last press.
  static constexpr uint32_t kVolumeMs = 2000;
  // While a game runs with the door open the playfield is dead; the tone
  // comes again this often until the door is closed.
  static constexpr uint32_t kToneRepeatMs = 6000;

  // Whether the machine has a door switch. Without one the door counts as
  // open for the tools, but nothing is reported: there is nothing to close.
  void SetHasDoorSwitch(bool has);
  // The coin door's switch changed.
  void SetDoorOpen(bool open, uint64_t nowMs);
  // The game: whether one is running, and whether its game-on circuit (high
  // power, GameCore::IsGameOn) is on.
  void SetGame(bool inGame, bool gameOn, uint64_t nowMs);
  // Whether there is a screen for the tools (ENTER opens them), and whether
  // they are open. While they are, nothing is shown: they cover it.
  void SetToolsAvailable(bool available);
  void SetToolsOpen(bool open);

  // The volume was changed with the coin door buttons: the new level, 0..100.
  void ShowVolume(int percent, uint64_t nowMs);
  // The same where the level is the host's and not known here (VPX): which
  // way it went, +1 or -1.
  void ShowVolumeStep(int direction, uint64_t nowMs);

  bool IsDoorOpen() const;
  Notice At(uint64_t nowMs) const;
  // Whether the warning tone is due now: when the door opens or high power
  // goes off in a game, and again every kToneRepeatMs while a game runs with
  // it so. Each tone is handed out once.
  bool TakeTone(uint64_t nowMs);

  // A notice's English text in `language` ("de", "it"; anything else is
  // English): `layoutTexts` (a scoreboard layout's translation for that
  // language) first, then PPUC's own. Text not known is returned as it is,
  // which leaves numbers alone.
  static std::string Translate(const std::string& text, const std::string& language,
                               const std::map<std::string, std::string>* layoutTexts = nullptr);
  // For the DMD's font: capitals, and umlauts and accents spelled out in
  // ASCII (MÜNZTÜR -> MUENZTUER).
  static std::string ForDmd(const std::string& text);

 private:
  bool ActiveLocked() const;

  mutable std::mutex m_mutex;
  bool m_hasDoorSwitch = false;
  bool m_doorOpen = false;
  uint64_t m_doorSinceMs = 0;
  bool m_inGame = false;
  bool m_powerOff = false;  // in a game, game-on off
  uint64_t m_powerSinceMs = 0;
  bool m_toolsAvailable = false;
  bool m_toolsOpen = false;
  int m_volume = -1;  // -1: not known, see m_volumeStep
  int m_volumeStep = 0;
  uint64_t m_volumeUntilMs = 0;
  bool m_tonePending = false;
  uint64_t m_lastToneMs = 0;
};

}  // namespace tools
