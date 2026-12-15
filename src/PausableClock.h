#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>

// The game's time, in milliseconds, that stands still while the game is paused.
//
// A ROM-less game is several parts that keep time: GameCore, the Lua rules, the
// playfield assist (tilt warnings, ball save) and the blinks of the
// interceptor. Each takes a clock. Given this one, they stop together when a
// service test freezes the game and go on together afterwards, with a mode
// timer, a ball save or a grace period exactly as long as it was when the test
// opened. Not pausing them, the time the test took would have been spent on the
// game: a mode would end while the operator watched a coil.
//
// Before the first pause it reads the steady clock, so a game that is never
// paused sees the same times it always did.
//
// Thread safe: the main thread pauses it, the switch thread reads it.
class PausableClock
{
 public:
  using BaseFn = std::function<uint64_t()>;

  // `base` is real time, for a test to drive; empty: the steady clock.
  explicit PausableClock(BaseFn base = {}) : m_base(std::move(base)) {}

  uint64_t NowMs() const
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    const uint64_t now = m_paused ? m_pausedSinceMs : BaseMs();
    return now - m_pausedTotalMs;
  }

  // Pausing twice is pausing once, and so is resuming.
  void SetPaused(bool paused)
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (paused == m_paused)
    {
      return;
    }
    const uint64_t now = BaseMs();
    if (paused)
    {
      m_pausedSinceMs = now;
    }
    else
    {
      m_pausedTotalMs += now - m_pausedSinceMs;
    }
    m_paused = paused;
  }

  bool Paused() const
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_paused;
  }

  // For the parts that take a std::function clock.
  std::function<uint64_t()> Fn()
  {
    return [this] { return NowMs(); };
  }

 private:
  uint64_t BaseMs() const
  {
    if (m_base)
    {
      return m_base();
    }
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
  }

  BaseFn m_base;
  mutable std::mutex m_mutex;
  bool m_paused = false;
  uint64_t m_pausedSinceMs = 0;
  uint64_t m_pausedTotalMs = 0;
};
