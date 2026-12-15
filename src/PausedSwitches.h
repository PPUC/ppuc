#pragma once

#include <cstdint>
#include <map>
#include <utility>
#include <vector>

// The switches a paused game is not told about, and what it is told when it
// goes on.
//
// While a service test has the game frozen, the playfield keeps moving: the
// coil test fires a jet bumper, the switch test is somebody's finger on a
// rollover, a drop target is pushed down by hand. None of that is play. The game
// is told nothing while it is paused, and on resume only the net change: a
// switch that is now in a different state than the game last knew. A jet that
// fired and opened again is not a change, so it does not score; a drop target
// left down is, because the game must agree with the playfield, so it counts as
// one hit -- the same as on a ROM game, whose switch matrix simply reads the new
// state when it runs again.
//
// Switches go out in switch number order, which is as good as any: they all
// happened "while the game was not looking".
//
// Not thread safe: the switch thread owns it.
class PausedSwitches
{
 public:
  // A switch state the game was given. Keeps what the game knows, to tell a net
  // change from a there-and-back.
  void NoteForwarded(int number, uint8_t state) { m_known[number] = state == 0 ? 0 : 1; }

  // A switch change the paused game is not given.
  void Hold(int number, uint8_t state)
  {
    const uint8_t value = state == 0 ? 0 : 1;
    if (m_known.find(number) == m_known.end() && m_held.find(number) == m_held.end())
    {
      // Never forwarded: the boards report changes, so before this one the
      // switch was the other way.
      m_known[number] = value == 0 ? 1 : 0;
    }
    m_held[number] = value;
  }

  bool Empty() const { return m_held.empty(); }

  // The net changes, oldest switch number first, and forgets the rest. The
  // caller forwards them (and NoteForwarded follows).
  std::vector<std::pair<int, uint8_t>> TakeNetChanges()
  {
    std::vector<std::pair<int, uint8_t>> changes;
    for (const auto& [number, state] : m_held)
    {
      const auto known = m_known.find(number);
      if (known == m_known.end() || known->second != state)
      {
        changes.emplace_back(number, state);
      }
    }
    m_held.clear();
    return changes;
  }

 private:
  std::map<int, uint8_t> m_known;
  std::map<int, uint8_t> m_held;
};
