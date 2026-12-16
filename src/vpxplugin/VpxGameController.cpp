#include "vpxplugin/VpxGameController.h"

#include <chrono>
#include <filesystem>
#include <system_error>

#include "AltSoundCommand.h"
#include "game/GameCore.h"
#include "scoreboard/ScoreboardYaml.h"

namespace
{
// Bound on what is kept for a table that never asks: VPX polls every few
// milliseconds, so anything near this is a table that stopped polling.
constexpr size_t kMaxPendingChanges = 4096;

uint64_t SteadyMs()
{
  return static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
          .count());
}

bool IsFile(const std::filesystem::path& path)
{
  std::error_code ec;
  return std::filesystem::is_regular_file(path, ec);
}

bool IsDirectory(const std::filesystem::path& path)
{
  std::error_code ec;
  return std::filesystem::is_directory(path, ec);
}

// 0xRRGGBB to VBScript's RGB(): red in the low byte.
int VbsColor(uint32_t rgb) { return static_cast<int>(((rgb >> 16) & 0xFF) | (rgb & 0xFF00) | ((rgb & 0xFF) << 16)); }
}  // namespace

void VpxGameController::Outputs::Set(int number, int value)
{
  auto [it, inserted] = state.try_emplace(number, value);
  if (!inserted)
  {
    if (it->second == value)
    {
      return;
    }
    it->second = value;
  }
  else if (value == 0)
  {
    return;  // never reported, and off: nothing changed for the table
  }
  if (changes.size() < kMaxPendingChanges)
  {
    changes.push_back({number, value});
  }
}

VpxGameController::VpxGameController(LogFn log)
    : m_log(std::move(log)),
      m_tools(
          m_runtime.Store().adjustments, [this](const std::string& name) { OnToolsAdjustmentChanged(name); },
          [this](bool error, const std::string& message) { Log(error, message); })
{
  m_tools.Configure(WpcCoinDoorButtons(), kWpcCoinDoorClosedSwitch);
}

CoinDoorButtons VpxGameController::WpcCoinDoorButtons()
{
  CoinDoorButtons buttons;
  buttons.numbers = {5, 6, 7, 8};
  return buttons;
}

void VpxGameController::SetCoinDoor(const CoinDoorButtons& buttons, int doorClosedSwitch)
{
  m_tools.Configure(buttons, doorClosedSwitch);
}

// Like OnAdjustmentChanged in ppuc-pinmame: applied (between games), written
// to state/adjustments.txt and told to the rules -- by the runtime.
void VpxGameController::OnToolsAdjustmentChanged(const std::string& name)
{
  m_runtime.OnAdjustmentChanged(name);
  Log(false, "Adjustment " + name + " = " + m_runtime.Store().adjustments.Display(name));
}

VpxGameController::~VpxGameController() { Stop(); }

std::string VpxGameController::FindGameFolder() const
{
  if (!m_gameFolder.empty())
  {
    return IsFile(std::filesystem::path(m_gameFolder) / "game.yaml") ? m_gameFolder : std::string();
  }
  if (m_gameName.empty())
  {
    return {};
  }
  for (const std::string& folder : m_searchFolders)
  {
    if (folder.empty())
    {
      continue;
    }
    const std::filesystem::path game = std::filesystem::path(folder) / m_gameName;
    if (IsFile(game / "game.yaml"))
    {
      return game.string();
    }
  }
  return {};
}

bool VpxGameController::StartRuntime(std::string* error, std::function<uint64_t()> clock)
{
  const std::string folder = FindGameFolder();
  if (folder.empty())
  {
    std::string searched;
    for (const std::string& f : m_searchFolders)
    {
      searched += (searched.empty() ? "" : ", ") + f;
    }
    *error = !m_gameFolder.empty() ? "the side-loaded game folder " + m_gameFolder + " has no game.yaml"
                                   : "no game folder '" + m_gameName +
                                         "' with a game.yaml in: " + (searched.empty() ? "(none)" : searched);
    return false;
  }

  const std::filesystem::path game(folder);
  ScriptGameRuntime::Options options;
  options.gameDir = folder;
  options.gameYaml = (game / "game.yaml").string();
  // A folder copied from the machine has its wiring; check the game against
  // it then. A folder made for VPX has none.
  if (IsFile(game / "io-boards.yaml"))
  {
    options.ioBoardsYaml = (game / "io-boards.yaml").string();
  }
  if (IsDirectory(game / "rules"))
  {
    options.rulesPath = (game / "rules").string();
  }
  options.engine.gameId = m_gameName;
  options.engine.dmdWidth = static_cast<uint16_t>(m_dmdWidth);
  options.engine.dmdHeight = static_cast<uint16_t>(m_dmdHeight);
  options.clock = std::move(clock);
  LoadScoreboard(folder);
  if (m_hasScoreboard)
  {
    options.scoreboardFeed = &m_scoreboardFeed;
  }
  else
  {
    // The facts alone, for a B2S backglass's score displays.
    m_scoreboardFeed.SetVars({}, {});
    options.factsFeed = &m_scoreboardFeed;
  }
  options.serviceNotice = &m_tools.Notice();
  if (m_media.volume)
  {
    m_tools.SetVolume(m_media.volume);
  }
  else
  {
    m_tools.SetVolume({});
  }

  {
    std::lock_guard<std::mutex> lock(m_outputMutex);
    m_lamps = {};
    m_solenoids = {};
    m_gi = {};
    m_gameOnRaw = 0;
    m_tiltInhibit = false;
    m_fastFlipOff.clear();
    // A new game starts with every insert in its own color: the table puts
    // back what the last one changed.
    for (const auto& [lamp, color] : m_lampColors)
    {
      m_lampColorsChanged.insert(lamp);
    }
    m_lampColors.clear();
    // And the GI its own colors; the next poll reports what that changed.
    for (ppuc::v2::GiProgram& program : m_giPrograms)
    {
      program = ppuc::v2::GiProgram();
    }
  }
  m_reportedFatal = false;

  Log(false, "Starting " + m_gameName + " from " + folder);
  if (!m_runtime.Start(options, *this, *error))
  {
    return false;
  }
  m_tools.SetAvailable(ToolsAvailable());
  if (ToolsAvailable())
  {
    Log(false, "Service tools: with the coin door open, its ENTER opens them over the scoreboard (" +
                   m_tools.Router().Buttons().Describe() + ")");
  }
  m_gameOnCoil = m_runtime.Game() ? m_runtime.Game()->GetConfig().gameOnCoil : 0;

  // Whatever the table set before the game ran (coin door closed, balls in
  // the trough) is the machine's starting position.
  std::lock_guard<std::mutex> lock(m_switchMutex);
  m_switchQueue.clear();
  for (const auto& [number, closed] : m_switches)
  {
    m_switchQueue.emplace_back(number, closed);
  }
  return true;
}

// Like ppuc-pinmame: a broken layout is reported, and the game plays without
// its scoreboard.
void VpxGameController::LoadScoreboard(const std::string& gameFolder)
{
  m_hasScoreboard = false;
  m_scoreboardLayout = {};
  m_scoreboardFolder.clear();
  const std::filesystem::path folder = std::filesystem::path(gameFolder) / "scoreboard";
  const std::filesystem::path layoutPath = folder / "scoreboard.yaml";
  if (!IsFile(layoutPath))
  {
    return;
  }
  std::string error;
  if (!scoreboard::LoadLayout(layoutPath.string(), &m_scoreboardLayout, &error))
  {
    Log(true, "Scoreboard not loaded: " + error);
    m_scoreboardLayout = {};
    return;
  }
  m_hasScoreboard = true;
  m_scoreboardFolder = folder.string();
  m_scoreboardFeed.SetVars(m_scoreboardLayout.playerVarNames, m_scoreboardLayout.ballVarNames);
  Log(false, "Scoreboard: " + layoutPath.string() + ", " + std::to_string(m_scoreboardLayout.width) + "x" +
                 std::to_string(m_scoreboardLayout.height) + ", " + std::to_string(m_scoreboardLayout.fields.size()) +
                 " fields");
}

bool VpxGameController::Run(std::string* error)
{
  if (IsRunning())
  {
    return true;
  }
  {
    std::lock_guard<std::mutex> lock(m_clockMutex);
    m_pausedTotalMs = 0;
    m_pausedSinceMs = 0;
    m_hasFence = false;
  }
  m_paused.store(false, std::memory_order_release);
  if (!StartRuntime(error, [this] { return GameClockMs(); }))
  {
    return false;
  }
  m_stop.store(false, std::memory_order_release);
  m_thread = std::thread(&VpxGameController::ThreadMain, this);
  return true;
}

bool VpxGameController::RunWithoutThread(std::string* error, std::function<uint64_t()> clock)
{
  m_testClock = clock;
  return StartRuntime(error, std::move(clock));
}

void VpxGameController::TickForTest()
{
  DrainSwitches();
  m_runtime.Tick();
  if (m_testClock) UpdateMechs(m_testClock());
  UpdateNotice(SteadyMs());
}

void VpxGameController::UpdateMechs(uint64_t nowMs)
{
  if (m_mechs.Empty()) return;
  m_mechs.Update(
      nowMs, [this](int number) { return GetSolenoid(number); },
      [this](int number, bool closed) { SetSwitch(number, closed); });
}

// What the notice needs from the game, and its tone. HIGH POWER OFF in a game
// is the game-on circuit off while a ball is played; ending a game turns it off
// on the way out, which is not worth a warning.
void VpxGameController::UpdateNotice(uint64_t nowMs)
{
  GameCore* game = m_runtime.Game();
  if (game != nullptr)
  {
    const bool inGame = game->IsInGame() && game->GetState() != GameState::GameEnding;
    m_tools.Notice().SetGame(inGame, game->IsGameOn(), nowMs);
  }
  if (m_tools.Notice().TakeTone(nowMs) && m_media.warningTone)
  {
    m_media.warningTone();
  }
}

void VpxGameController::Stop()
{
  if (m_thread.joinable())
  {
    m_stop.store(true, std::memory_order_release);
    m_thread.join();
  }
  m_tools.Close();
  m_runtime.Stop();
}

void VpxGameController::SetPaused(bool paused)
{
  std::lock_guard<std::mutex> lock(m_clockMutex);
  if (paused == m_paused.load(std::memory_order_acquire))
  {
    return;
  }
  const uint64_t now = SteadyMs();
  if (paused)
  {
    m_pausedSinceMs = now;
  }
  else
  {
    m_pausedTotalMs += now - m_pausedSinceMs;
  }
  m_paused.store(paused, std::memory_order_release);
}

void VpxGameController::SetTimeFence(double seconds)
{
  std::lock_guard<std::mutex> lock(m_clockMutex);
  if (seconds <= 0.0)
  {
    m_hasFence = false;
    return;
  }
  const double fenceMs = seconds * 1000.0;
  if (!m_hasFence)
  {
    // The first fence: the game clock goes on from where it is, VPX's game
    // time is counted from here
    const uint64_t now = m_paused.load(std::memory_order_acquire) ? m_pausedSinceMs : SteadyMs();
    m_fenceOffsetMs = static_cast<int64_t>(now - m_pausedTotalMs) - static_cast<int64_t>(fenceMs);
    m_hasFence = true;
  }
  m_fenceMs = fenceMs;
}

uint64_t VpxGameController::GameClockMs()
{
  std::lock_guard<std::mutex> lock(m_clockMutex);
  const uint64_t now = m_paused.load(std::memory_order_acquire) ? m_pausedSinceMs : SteadyMs();
  uint64_t clock = now - m_pausedTotalMs;
  if (m_hasFence)
  {
    // Not past the fence: the time the game would run ahead of VPX is time it
    // waits, as PinMAME does, so that it goes on smoothly once VPX moves on
    const int64_t fence = static_cast<int64_t>(m_fenceMs) + m_fenceOffsetMs;
    if (fence >= 0 && static_cast<int64_t>(clock) > fence)
    {
      m_pausedTotalMs += clock - static_cast<uint64_t>(fence);
      clock = static_cast<uint64_t>(fence);
    }
  }
  return clock;
}

void VpxGameController::ThreadMain()
{
  auto next = std::chrono::steady_clock::now();
  while (!m_stop.load(std::memory_order_acquire))
  {
    next += std::chrono::milliseconds(1);
    if (!m_paused.load(std::memory_order_acquire))
    {
      DrainSwitches();
      m_runtime.Tick();
      UpdateMechs(GameClockMs());
      UpdateNotice(SteadyMs());
      if (!m_reportedFatal && m_runtime.HasFatalError())
      {
        // The rules stop; the game core keeps the machine safe and playable.
        m_reportedFatal = true;
        Log(true, "Lua rules error: " + m_runtime.FatalError());
      }
    }
    const auto now = std::chrono::steady_clock::now();
    if (next < now - std::chrono::milliseconds(50))
    {
      next = now;  // a long stall (a breakpoint, a slow script): do not race to catch up
    }
    std::this_thread::sleep_until(next);
  }
}

void VpxGameController::DrainSwitches()
{
  std::vector<std::pair<int, bool>> pending;
  {
    std::lock_guard<std::mutex> lock(m_switchMutex);
    pending.swap(m_switchQueue);
  }
  for (const auto& [number, closed] : pending)
  {
    // The coin door's buttons, while the tools or the volume have them, are
    // not the game's.
    if (m_tools.OnSwitch(number, closed, SteadyMs()))
    {
      continue;
    }
    m_runtime.OnSwitch(number, closed ? 1 : 0);
  }
}

void VpxGameController::SetSwitch(int number, bool closed)
{
  if (const auto mapped = m_switchMap.find(number); mapped != m_switchMap.end())
  {
    number = mapped->second;
  }
  std::lock_guard<std::mutex> lock(m_switchMutex);
  auto [it, inserted] = m_switches.try_emplace(number, closed);
  if (!inserted)
  {
    if (it->second == closed)
    {
      return;
    }
    it->second = closed;
  }
  m_switchQueue.emplace_back(number, closed);
}

bool VpxGameController::GetSwitch(int number) const
{
  if (const auto mapped = m_switchMap.find(number); mapped != m_switchMap.end())
  {
    number = mapped->second;
  }
  std::lock_guard<std::mutex> lock(m_switchMutex);
  const auto it = m_switches.find(number);
  return it != m_switches.end() && it->second;
}

bool VpxGameController::GetLamp(int number) const
{
  std::lock_guard<std::mutex> lock(m_outputMutex);
  const auto it = m_lamps.state.find(number);
  return it != m_lamps.state.end() && it->second != 0;
}

bool VpxGameController::GetSolenoid(int number) const
{
  std::lock_guard<std::mutex> lock(m_outputMutex);
  const auto it = m_solenoids.state.find(number);
  return it != m_solenoids.state.end() && it->second != 0;
}

int VpxGameController::GetGIString(int number) const
{
  std::lock_guard<std::mutex> lock(m_outputMutex);
  const auto it = m_gi.state.find(number);
  return it == m_gi.state.end() ? 0 : it->second;
}

std::vector<VpxGameController::Change> VpxGameController::TakeChangedLamps()
{
  std::lock_guard<std::mutex> lock(m_outputMutex);
  std::vector<Change> out;
  out.swap(m_lamps.changes);
  if (m_outputMode >= 2)
  {
    for (auto& change : out) change.value = change.value != 0 ? 255 : 0;
  }
  return out;
}

std::vector<VpxGameController::Change> VpxGameController::TakeChangedSolenoids()
{
  std::lock_guard<std::mutex> lock(m_outputMutex);
  std::vector<Change> out;
  out.swap(m_solenoids.changes);
  if (m_outputMode >= 1)
  {
    for (auto& change : out) change.value = change.value != 0 ? 255 : 0;
  }
  return out;
}

std::vector<VpxGameController::Change> VpxGameController::TakeChangedGIStrings()
{
  std::lock_guard<std::mutex> lock(m_outputMutex);
  std::vector<Change> out;
  out.swap(m_gi.changes);
  if (m_outputMode >= 2)
  {
    for (auto& change : out) change.value = change.value * 255 / 8;  // WPC's 8 levels
  }
  return out;
}

void VpxGameController::SetSolenoidLocked(int number, int value) const
{
  if (number != 0 && number == m_gameOnCoil)
  {
    m_gameOnRaw = value;
    value = (value != 0 && !m_tiltInhibit) ? 1 : 0;
  }
  m_solenoids.Set(number, value);
}

void VpxGameController::DriveSolenoid(int number, uint8_t state) const
{
  std::lock_guard<std::mutex> lock(m_outputMutex);
  SetSolenoidLocked(number, state != 0 ? 1 : 0);
}

void VpxGameController::SetLamp(int number, uint8_t state) const
{
  std::lock_guard<std::mutex> lock(m_outputMutex);
  m_lamps.Set(number, state != 0 ? 1 : 0);
}

void VpxGameController::SetGi(int string, uint8_t level)
{
  std::lock_guard<std::mutex> lock(m_outputMutex);
  m_gi.Set(string - 1, level > 8 ? 8 : level);
}

int VpxGameController::GetLampColor(int number) const
{
  std::lock_guard<std::mutex> lock(m_outputMutex);
  const auto it = m_lampColors.find(number);
  return it == m_lampColors.end() ? kLampColorConfigured : it->second;
}

std::vector<VpxGameController::Change> VpxGameController::TakeChangedLampColors()
{
  std::lock_guard<std::mutex> lock(m_outputMutex);
  std::vector<Change> out;
  out.reserve(m_lampColorsChanged.size());
  for (int lamp : m_lampColorsChanged)
  {
    const auto it = m_lampColors.find(lamp);
    out.push_back({lamp, it == m_lampColors.end() ? kLampColorConfigured : it->second});
  }
  m_lampColorsChanged.clear();
  return out;
}

bool VpxGameController::SetLampColor(int lamp, bool configured, uint32_t rgb)
{
  const int color = VbsColor(rgb);
  std::lock_guard<std::mutex> lock(m_outputMutex);
  const auto it = m_lampColors.find(lamp);
  if (configured)
  {
    if (it == m_lampColors.end())
    {
      return true;
    }
    m_lampColors.erase(it);
  }
  else
  {
    if (it != m_lampColors.end() && it->second == color)
    {
      return true;
    }
    m_lampColors[lamp] = color;
  }
  m_lampColorsChanged.insert(lamp);
  return true;
}

int VpxGameController::GiColorLocked(int index, uint64_t nowMs) const
{
  const ppuc::v2::GiProgram& program = m_giPrograms[index];
  if (program.effect == ppuc::v2::kGiEffectDefault || program.colorCount == 0)
  {
    return kLampColorConfigured;
  }
  const uint64_t elapsed = nowMs - m_giProgramStartMs[index];
  return VbsColor(ppuc::v2::GiProgramColorAt(program, static_cast<uint32_t>(elapsed)));
}

int VpxGameController::GetGIColor(int number)
{
  if (number < 0 || number >= static_cast<int>(ppuc::v2::kGiStrings))
  {
    return kLampColorConfigured;
  }
  const uint64_t now = GameClockMs();
  std::lock_guard<std::mutex> lock(m_outputMutex);
  return GiColorLocked(number, now);
}

std::vector<VpxGameController::Change> VpxGameController::TakeChangedGIColors()
{
  const uint64_t now = GameClockMs();
  std::lock_guard<std::mutex> lock(m_outputMutex);
  std::vector<Change> out;
  for (int i = 0; i < static_cast<int>(ppuc::v2::kGiStrings); ++i)
  {
    const int color = GiColorLocked(i, now);
    if (color != m_giColorsReported[i])
    {
      m_giColorsReported[i] = color;
      out.push_back({i, color});
    }
  }
  return out;
}

// What libppuc's ResolveGiColorProgram makes of a call, short of the
// configured colors, which a side-loaded game does not have: the kit says
// "default" for them.
bool VpxGameController::SetGiProgram(int string, const std::vector<uint32_t>& colors, const std::string& effect,
                                     uint16_t periodMs)
{
  if (string < 1 || string > static_cast<int>(ppuc::v2::kGiStrings))
  {
    return false;
  }
  ppuc::v2::GiProgram program;
  program.string = static_cast<uint8_t>(string);
  program.effect = effect == "cycle"    ? ppuc::v2::kGiEffectCycle
                   : effect == "fade"   ? ppuc::v2::kGiEffectFade
                   : effect == "static" ? ppuc::v2::kGiEffectStatic
                                        : ppuc::v2::kGiEffectDefault;
  for (uint32_t color : colors)
  {
    if (program.colorCount == ppuc::v2::kGiProgramMaxColors)
    {
      break;
    }
    program.colors[program.colorCount++] = color & 0xFFFFFF;
  }
  program.periodMs = periodMs;
  if (program.effect != ppuc::v2::kGiEffectDefault && (program.colorCount <= 1 || program.periodMs == 0))
  {
    program.effect = ppuc::v2::kGiEffectStatic;
    program.colorCount = program.colorCount > 0 ? 1 : 0;
    program.periodMs = 0;
  }
  if (program.colorCount == 0 || program.effect == ppuc::v2::kGiEffectDefault)
  {
    program = ppuc::v2::GiProgram();
    program.string = static_cast<uint8_t>(string);
  }
  const uint64_t now = GameClockMs();
  std::lock_guard<std::mutex> lock(m_outputMutex);
  ppuc::v2::GiProgram& current = m_giPrograms[string - 1];
  // As on a board: the same program again keeps running, a fade does not jump.
  if (current != program)
  {
    current = program;
    m_giProgramStartMs[string - 1] = now;
  }
  return true;
}

bool VpxGameController::GetFastFlip(int coil) const
{
  std::lock_guard<std::mutex> lock(m_outputMutex);
  return m_fastFlipOff.count(coil) == 0;
}

void VpxGameController::SetFastFlip(int coil, uint8_t enabled)
{
  std::lock_guard<std::mutex> lock(m_outputMutex);
  if (enabled != 0)
  {
    m_fastFlipOff.erase(coil);
  }
  else
  {
    m_fastFlipOff.insert(coil);
  }
}

void VpxGameController::SetTiltInhibit(int /*number*/, uint8_t state)
{
  std::lock_guard<std::mutex> lock(m_outputMutex);
  m_tiltInhibit = state != 0;
  if (m_gameOnCoil != 0)
  {
    SetSolenoidLocked(m_gameOnCoil, m_gameOnRaw);
  }
}

void VpxGameController::OnDmdFrame(const uint8_t* data, int depth, int width, int height)
{
  if (width != m_dmdWidth || height != m_dmdHeight || depth <= 0 || depth > 8)
  {
    return;
  }
  const float scale = 1.0f / static_cast<float>((1 << depth) - 1);
  const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
  std::lock_guard<std::mutex> lock(m_dmdMutex);
  m_dmdFrame.resize(count);
  for (size_t i = 0; i < count; ++i)
  {
    // The canvas level is the dot's duty cycle: linear, as LUM32F wants.
    m_dmdFrame[i] = static_cast<float>(data[i]) * scale;
  }
  ++m_dmdFrameId;
}

unsigned int VpxGameController::CopyDmdFrame(std::vector<float>& out) const
{
  std::lock_guard<std::mutex> lock(m_dmdMutex);
  if (m_dmdFrame.empty())
  {
    out.assign(static_cast<size_t>(m_dmdWidth) * static_cast<size_t>(m_dmdHeight), 0.0f);
  }
  else
  {
    out = m_dmdFrame;
  }
  return m_dmdFrameId;
}

bool VpxGameController::PlaySound(const std::string& path)
{
  // On a stream of the plugin's own on VPX's sound device (PpucPlugin.cpp).
  if (m_media.playFile && m_media.playFile(path))
  {
    return true;
  }
  Log(false, "playSound not played in VPX: " + path);
  return false;
}

void VpxGameController::Speak(const std::string& text) { Log(false, "speech (not yet spoken in VPX): " + text); }

void VpxGameController::Trigger(char source, uint16_t id, uint8_t value)
{
  // 'F' is a board effect, for io-boards; a table has none.
  if (source != 'F' && m_media.trigger)
  {
    m_media.trigger(source, id, value);
  }
}

bool VpxGameController::SoundCommand(int board, uint32_t cmd)
{
  if (!m_media.soundBytes)
  {
    return false;
  }
  std::vector<uint32_t> bytes;
  std::string error;
  if (!AltSoundCommand::Encode(m_soundHardware, cmd, &bytes, &error))
  {
    if (!m_reportedSoundError)
    {
      m_reportedSoundError = true;
      Log(true, "ppuc.soundCommand not sent: " + error + " (altsoundHardware " +
                    AltSoundCommand::HardwareName(m_soundHardware) + ")");
    }
    return false;
  }
  m_media.soundBytes(board, bytes);
  return true;
}

void VpxGameController::Log(bool error, const std::string& message)
{
  if (m_log)
  {
    m_log(error, message);
  }
}
