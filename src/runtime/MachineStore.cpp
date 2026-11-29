#include "runtime/MachineStore.h"

#include <cstdio>
#include <filesystem>

namespace
{
const char* const kAdjustmentsFile = "adjustments.txt";
const char* const kMachineMemoryFile = "memory.txt";
const char* const kSwitchReportFile = "switch-report.txt";
}  // namespace

bool MachineStore::Open(const std::string& gameDir)
{
  m_directory = MachineState::StateDirectory(gameDir);
  if (m_directory.empty())
  {
    printf("PPUC: no game folder, so adjustments, machine memory and the switch report last only this session\n");
    return false;
  }
  LoadFile(kAdjustmentsFile, adjustments);
  LoadFile(kMachineMemoryFile, machineMemory);
  LoadFile(kSwitchReportFile, switchReport);
  printf("PPUC: machine state in %s\n", m_directory.c_str());
  return true;
}

std::string MachineStore::FilePath(const char* file) const
{
  if (m_directory.empty())
  {
    return {};
  }
  return (std::filesystem::path(m_directory) / file).string();
}

template <typename T>
void MachineStore::LoadFile(const char* file, T& target)
{
  const std::string path = FilePath(file);
  std::string content;
  std::string error;
  // A file that is not there is a machine that never kept anything yet.
  if (path.empty() || !MachineState::ReadFile(path, &content, &error))
  {
    return;
  }
  int bad = 0;
  target.Load(MachineState::Parse(content, &bad));
  if (bad != 0)
  {
    printf("PPUC: skipped %d unreadable line(s) in %s\n", bad, path.c_str());
  }
}

void MachineStore::WriteFile(const char* file, const StateEntries& entries, const char* header)
{
  const std::string path = FilePath(file);
  if (path.empty())
  {
    return;
  }
  std::string error;
  if (!MachineState::WriteFileAtomically(path, MachineState::Format(entries, header), &error))
  {
    printf("PPUC: could not save %s: %s\n", file, error.c_str());
  }
}

void MachineStore::SaveAdjustments()
{
  WriteFile(kAdjustmentsFile, adjustments.Save(),
            "PPUC adjustments, as set at the machine. Only values that differ from\n"
            "the default are listed; delete a line to go back to the default.");
}

void MachineStore::SaveSwitchReport()
{
  WriteFile(kSwitchReportFile, switchReport.Save(),
            "PPUC switch report: games counted, and per switch seen working the\n"
            "games it has sat through since it last changed.");
}

void MachineStore::SaveMachineMemory()
{
  WriteFile(kMachineMemoryFile, machineMemory.Save(), "PPUC machine memory: what the game's rules keep (ppuc.nvSet).");
}

void MachineStore::Service(bool gameRunning, uint64_t nowMs, bool force)
{
  bool gameEnded = false;
  if (gameRunning != m_lastGameRunning)
  {
    m_lastGameRunning = gameRunning;
    if (gameRunning)
    {
      switchReport.NoteGameStarted(nowMs);
    }
    else
    {
      gameEnded = true;
      for (const auto& entry : switchReport.NoteGameEnded(nowMs))
      {
        printf("PPUC: switch report: switch %d (%s) has not changed in %u games\n", entry.number,
               entry.description.c_str(), entry.idleGames);
      }
    }
  }

  if (adjustments.TakeDirty())
  {
    SaveAdjustments();
  }
  if ((gameEnded || force) && switchReport.TakeDirty())
  {
    SaveSwitchReport();
  }
  if (machineMemory.TakeDirty())
  {
    m_machineMemoryPending = true;
  }
  if (m_machineMemoryPending && (force || gameEnded || (!gameRunning && nowMs >= m_machineMemoryWriteAtMs)))
  {
    SaveMachineMemory();
    m_machineMemoryPending = false;
    m_machineMemoryWriteAtMs = nowMs + kMachineMemoryWriteMs;
  }
}
