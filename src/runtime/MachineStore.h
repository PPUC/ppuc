#pragma once

#include <cstdint>
#include <string>

#include "Adjustments.h"
#include "MachineState.h"
#include "SwitchReport.h"

// What a machine keeps between sessions, in the game folder's state/ (see
// MachineState.h): the operator's adjustments, the rules' machine memory and
// the switch report, and when each is written.
//
// Not thread-safe. One thread owns it -- in ppuc-pinmame the main thread,
// because a file write with its flush can take a USB stick tens of
// milliseconds and the switch thread must never wait for one.
class MachineStore
{
 public:
  // The rules may set machine memory as often as they like. Outside a game it
  // is written at most this often; during one, only once the game is over, so a
  // rule cannot make the screens wait for the stick mid-ball.
  static constexpr uint64_t kMachineMemoryWriteMs = 5000;

  // Finds state/ under `gameDir` and loads what is there. Returns false, and
  // keeps everything for this session only, when there is no game folder.
  bool Open(const std::string& gameDir);
  bool IsPersistent() const { return !m_directory.empty(); }
  const std::string& Directory() const { return m_directory; }

  // A game starting or ending, for the switch report, and whatever is waiting
  // to be written. `force` (at exit) writes everything still pending.
  void Service(bool gameRunning, uint64_t nowMs, bool force);

  void SaveAdjustments();
  void SaveSwitchReport();
  void SaveMachineMemory();

  Adjustments adjustments;
  MachineMemory machineMemory;
  SwitchReport switchReport;

 private:
  std::string FilePath(const char* file) const;
  template <typename T>
  void LoadFile(const char* file, T& target);
  void WriteFile(const char* file, const StateEntries& entries, const char* header);

  std::string m_directory;
  uint64_t m_machineMemoryWriteAtMs = 0;
  bool m_machineMemoryPending = false;
  bool m_lastGameRunning = false;
};
