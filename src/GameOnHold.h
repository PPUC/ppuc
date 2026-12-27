#pragma once

#include <cstdint>

// Bridges the gaps PinMAME makes in the game-on solenoid of the later Playmatic
// games and may make in that of the later Inder games.
//
// play.c clears all solenoids every second frame and sets each again when the
// ROM strobes it. Whenever another coil comes first, the game-on is off until
// its own turn, although the ROM never let go of it. To ppuc that was the end of
// the game: the boards cut the flippers and the rules started over.

// libppuc's platform numbers (its src/Platforms.h, not installed for ppuc).
inline constexpr int kGameOnPlatformPlaymatic2 = 46;
inline constexpr int kGameOnPlatformPlaymatic4 = 47;
inline constexpr int kGameOnPlatformInder2 = 54;

// How long the solenoid must be off to count as off. The gap is one pass of the
// ROM's lamp and solenoid strobe: 8 columns, one per interrupt, which play.c
// raises every 10 to 20 ms: 160 ms at most. That is read from the driver, not
// measured with a ROM.
//
// It is also how much longer the flippers stay live after a game or a tilt. The
// coin door cuts them on the boards, without this.
inline constexpr uint32_t kPlaymaticGameOnHoldMs = 200;

// inder.c clears its solenoids every fourth frame and shows what the ROM wrote
// again within the next one, 17 ms. How often the ROM writes them is not known.
// Once per pass of its 8 display digits, one per interrupt at 180 to 250 Hz,
// would be up to 44 ms. The Playmatics' time covers that well.
inline constexpr uint32_t kInderGameOnHoldMs = kPlaymaticGameOnHoldMs;

// 0 where PinMAME reports the solenoid steadily: everywhere else.
inline constexpr uint32_t GameOnHoldMs(int platform)
{
  if (platform == kGameOnPlatformInder2) return kInderGameOnHoldMs;
  return platform == kGameOnPlatformPlaymatic2 || platform == kGameOnPlatformPlaymatic4 ? kPlaymaticGameOnHoldMs : 0;
}

class GameOnHold
{
 public:
  explicit GameOnHold(uint32_t holdMs) : m_holdMs(holdMs) {}

  // The state to act on for what PinMAME reports now. On is on at once.
  uint8_t Filter(uint8_t reported, uint64_t nowMs)
  {
    if (reported != 0)
    {
      m_on = true;
      m_lastOnMs = nowMs;
    }
    else if (m_on && nowMs - m_lastOnMs >= m_holdMs)
    {
      m_on = false;
    }
    return m_on ? 1 : 0;
  }

  // For a new ROM or new sources: nothing is held over from before.
  void Reset() { m_on = false; }

 private:
  uint32_t m_holdMs;
  bool m_on = false;
  uint64_t m_lastOnMs = 0;
};
