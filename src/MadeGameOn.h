#pragma once

#include <cstdint>

// The game-on solenoid of the machines that have no single one. PinMAME takes it
// from elsewhere to release the flippers (core_updateSw in zac.c and mac.c), and
// ppuc does the same:
//
// - Zaccaria, generation 1: solenoid 26 is on while no game runs.
// - Zaccaria, generation 2: lamp 20 is on while a game runs.
// - MAC: solenoids 9 and 15 are both on while a game runs.
//
// ppuc reports it as a solenoid of its own, so everything behind it, the boards
// included, works as with a SAM, whose 33 PinMAME makes up as well.

// libppuc's platform numbers (its src/Platforms.h, not installed for ppuc).
inline constexpr int kGameOnPlatformZac1 = 48;
inline constexpr int kGameOnPlatformZac2 = 49;
inline constexpr int kGameOnPlatformMac = 56;

// Free on all of them: PinMAME offers 1 to 32 and 45 to 48.
inline constexpr uint16_t kMadeGameOnSolenoid = 33;
inline constexpr uint16_t kZac1GameOverSolenoid = 26;
inline constexpr uint16_t kZac2GameOnLamp = 20;
inline constexpr uint16_t kMacGameOnSolenoid = 9;
inline constexpr uint16_t kMacGameOnSolenoid2 = 15;

inline constexpr bool MakesGameOn(int platform)
{
  return platform == kGameOnPlatformZac1 || platform == kGameOnPlatformZac2 || platform == kGameOnPlatformMac;
}

class MadeGameOn
{
 public:
  // How long a generation 1 must have shown "no game" before its absence means
  // a game. Solenoid 26 is off before the ROM has written it at all, and a RAM
  // test may flash it: neither may give the flippers power while the ROM boots.
  static constexpr uint32_t kArmMs = 500;

  explicit MadeGameOn(int platform) : m_platform(platform) {}

  // The solenoid's state, from what PinMAME reports of its source. Only a MAC
  // has a second one.
  uint8_t State(uint8_t source, uint8_t source2, uint64_t nowMs)
  {
    if (m_platform == kGameOnPlatformMac) return source != 0 && source2 != 0 ? 1 : 0;
    if (m_platform == kGameOnPlatformZac2) return source != 0 ? 1 : 0;
    if (m_platform != kGameOnPlatformZac1) return 0;
    if (source == 0)
    {
      m_gameOver = false;
      return m_armed ? 1 : 0;
    }
    if (!m_gameOver)
    {
      m_gameOver = true;
      m_gameOverSinceMs = nowMs;
    }
    if (nowMs - m_gameOverSinceMs >= kArmMs) m_armed = true;
    return 0;
  }

  // For a new ROM or new sources.
  void Reset()
  {
    m_armed = false;
    m_gameOver = false;
  }

 private:
  int m_platform;
  bool m_armed = false;
  bool m_gameOver = false;
  uint64_t m_gameOverSinceMs = 0;
};
