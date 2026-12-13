#include "runtime/ScriptGameRuntime.h"

#include <chrono>

#include "game/GameCore.h"
#include "runtime/GameRulesBridge.h"
#include "runtime/RulesScripts.h"
#include "runtime/ScoreboardFacts.h"

// The engine's sinks. ScriptEngine calls them from Update(), i.e. from Tick(),
// so they run on the runtime's thread.
class ScriptGameRuntime::EngineHost final : public GameEngineHost
{
 public:
  explicit EngineHost(ScriptGameRuntime& runtime) : m_runtime(runtime) {}

  // ScriptEngine drives coils through MachineIo, not through these.
  void OnCoilChanged(uint16_t, uint8_t) override {}
  void OnRunStateChanged(int) override {}

  void OnGameRunningChanged(bool running) override
  {
    m_runtime.m_gameRunning = running;
    m_runtime.m_host->OnGameRunningChanged(running);
    NoteGameRunning(m_runtime.Parts(), running);
  }

  void OnBallInPlayChanged(bool inPlay) override
  {
    m_runtime.m_host->OnBallInPlayChanged(inPlay);
    NoteBallInPlay(m_runtime.Parts(), inPlay);
  }

  void OnCurrentBallChanged(uint8_t ball) override
  {
    m_runtime.m_host->Log(false, "Ball: " + std::to_string(ball));
    NoteCurrentBall(m_runtime.Parts(), ball);
  }

  void OnCurrentPlayerChanged(uint8_t player) override
  {
    m_runtime.m_host->Log(false, "Player: " + std::to_string(player));
    NoteCurrentPlayer(m_runtime.Parts(), player);
  }

  void OnDmdFrame(const uint8_t* pData, int depth, int width, int height) override
  {
    m_runtime.m_host->OnDmdFrame(pData, depth, width, height);
  }

  void OnLogMessage(bool error, const char* message) override { m_runtime.m_host->Log(error, message); }

  // Not produced by a ROM-less engine.
  void OnDmdRgb16Frame(const uint16_t*, int, int) override {}
  void OnDmdRgb24Frame(const uint8_t*, int, int) override {}
  void OnSegmentDigit(int, int) override {}
  void OnPlayerScore(int, int) override {}
  void OnLightEffect(int, uint8_t, uint16_t, uint8_t, const uint32_t*, uint16_t, bool, uint8_t) override {}
  void OnLightEffectsReset() override {}
  int OnAudioFormat(int, int, int samplesPerFrame) override { return samplesPerFrame; }
  void OnAudioFrames(const int16_t*, int) override {}
  void OnSoundCommand(int, int) override {}

 private:
  ScriptGameRuntime& m_runtime;
};

ScriptGameRuntime::ScriptGameRuntime() = default;

ScriptGameRuntime::~ScriptGameRuntime() { Stop(); }

uint64_t ScriptGameRuntime::NowMs() const
{
  if (m_options.clock)
  {
    return m_options.clock();
  }
  return static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
          .count());
}

RulesParts ScriptGameRuntime::Parts()
{
  RulesParts parts;
  parts.rules = m_rules.get();
  if (m_base.playfieldAssist)
  {
    parts.assist = &m_assist;
    parts.assistMutex = &m_assistMutex;
  }
  parts.outputs = &m_outputs;
  parts.sink = m_host;
  parts.game = m_engine ? &m_engine->Game() : nullptr;
  return parts;
}

GameCore* ScriptGameRuntime::Game() { return m_engine ? &m_engine->Game() : nullptr; }

bool ScriptGameRuntime::HasFatalError() const { return m_rules && m_rules->HasFatalError(); }

std::string ScriptGameRuntime::FatalError() const { return m_rules ? m_rules->GetFatalError() : std::string(); }

void ScriptGameRuntime::ConfigureRules()
{
  ScriptRuntimeHost* host = m_host;
  const std::string gameDir = m_options.gameDir;

  m_rules->SetDebug(m_options.debug);
  if (m_options.clock)
  {
    m_rules->SetClock(m_options.clock);
  }
  m_rules->SetAdjustments(&m_store.adjustments);
  m_rules->SetMachineMemory(&m_store.machineMemory);
  m_rules->SetSwitchReport(&m_store.switchReport);
  m_rules->SetSwitchGroups(m_options.switchGroups);
  if (m_options.scoreboardFeed != nullptr)
  {
    m_rules->SetScoreboardFeed(m_options.scoreboardFeed);
  }

  // The two rules actions the interceptor does not own. Ball search is the
  // host's (a simulated ball does not get stuck), so holding it does nothing.
  m_outputs.grantBallSave = [this](uint32_t durationMs)
  {
    std::lock_guard<std::mutex> lock(m_assistMutex);
    m_assist.GrantBallSave(durationMs);
  };
  m_outputs.holdBallSearch = [](bool) {};
  m_outputs.sendSwitch = [this](int number, uint8_t state)
  {
    if (m_engine)
    {
      m_engine->SendSwitch(number, state);
    }
  };
  m_rules->SetActionCallback([this](const RulesAction& action) { m_outputs.HandleAction(*m_host, action); });

  m_rules->SetSoundCallback(
      [host, gameDir](const std::string& file) -> bool
      {
        std::string path;
        if (!ResolveGameFilePath(gameDir, file, &path))
        {
          host->Log(true, "playSound: '" + file + "' is not a path inside the game folder");
          return false;
        }
        return host->PlaySound(path);
      });
  m_rules->SetSpeechCallback([host](const std::string& text) { host->Speak(text); });
  m_rules->SetGiProgramCallback(
      [host](int string, const std::vector<uint32_t>& colors, const std::string& effect, uint16_t periodMs)
      { return host->SetGiProgram(string, colors, effect, periodMs); });
  m_rules->SetLampColorCallback([host](int lamp, bool configured, uint32_t rgb)
                                { return host->SetLampColor(lamp, configured, rgb); });
  m_rules->SetTriggerCallback([host](char source, uint16_t id, uint8_t value) { host->Trigger(source, id, value); });
  m_rules->SetSerumSceneCallback([host](uint16_t id) { host->SerumScene(id); });
  m_rules->SetSoundCommandCallback([host](int board, uint32_t cmd) { return host->SoundCommand(board, cmd); });
}

bool ScriptGameRuntime::Start(const Options& options, ScriptRuntimeHost& host, std::string& error)
{
  Stop();
  m_options = options;
  m_host = &host;
  m_scoreboardPublished = false;
  error.clear();

  if (!LoadMachineBaseConfig(options.gameYaml, options.ioBoardsYaml, true, &m_base, &error))
  {
    return false;
  }
  if (!m_base.hasGameConfig)
  {
    error = options.gameYaml + " has no enabled emGame: block, so there is no ROM-less game to run";
    return false;
  }

  if (options.clock)
  {
    m_assist.SetClock(options.clock);
    const std::function<uint64_t()> clock = options.clock;
    m_outputs.SetClock([clock] { return std::chrono::steady_clock::time_point(std::chrono::milliseconds(clock())); });
  }
  if (m_base.playfieldAssist)
  {
    m_assist.SetTiltConfig(m_base.tilt);
    m_assist.SetBallSaveConfig(m_base.ballSave);
    LogPlayfieldAssist(m_base.tilt, m_assist.GetBallSaveConfig());
  }

  // Adjustments, machine memory and the switch report from state/, and the
  // adjustments into the configuration before anything uses it.
  m_store.Open(options.gameDir);
  DefineMachineAdjustments(m_store.adjustments, m_base);
  const AdjustedMachineConfig adjusted = ApplyMachineAdjustments(m_store.adjustments, m_base);
  if (m_base.playfieldAssist)
  {
    m_assist.SetTiltConfig(adjusted.tilt);
    m_assist.SetBallSaveConfig(adjusted.ballSave);
  }
  m_store.switchReport.SetThresholdGames(adjusted.switchReportGames);

  std::vector<std::string> scripts;
  if (!options.rulesPath.empty())
  {
    std::string kitDir;
    std::vector<KitAddon> addons;
    if (!CollectGameScripts(options.rulesPath, options.gameYaml, scripts, kitDir, error, &addons))
    {
      error += ": " + options.rulesPath;
      return false;
    }
    m_kitDir = kitDir;
    if (!kitDir.empty() && m_host != nullptr)
    {
      m_host->Log(false, "game kit from " + kitDir);
      for (const KitAddon& addon : addons) m_host->Log(false, "kit add-on " + DescribeKitAddon(addon));
    }
    m_rules = std::make_unique<LuaRulesEngine>();
    ConfigureRules();
  }

  ScriptEngine::MachineIo io = MakeScriptMachineIo(Parts());
  io.setGi = [this](int string, uint8_t level) { m_host->SetGi(string, level); };
  io.setTiltInhibit = [this](int number, uint8_t state) { m_host->SetTiltInhibit(number, state); };
  io.setFastFlip = [this](int coil, uint8_t enabled) { m_host->SetFastFlip(coil, enabled); };
  m_engine = std::make_unique<ScriptEngine>(options.engine, adjusted.game, std::move(io));
  if (options.clock)
  {
    m_engine->SetClock(options.clock);
  }
  // Before the scripts load: this is what makes ppuc.game and ppuc.dmd exist.
  AttachRulesToScriptEngine(*m_engine, m_rules.get());

  m_engineHost = std::make_unique<EngineHost>(*this);
  m_engine->SetHost(m_engineHost.get());
  if (options.serviceNotice != nullptr)
  {
    scoreboard::Feed* feed = options.scoreboardFeed;
    m_engine->SetServiceNotice(options.serviceNotice,
                               [feed] { return feed != nullptr ? feed->Value("language") : std::string(); });
  }

  if (m_rules && !m_rules->LoadScripts(scripts, error))
  {
    m_engine.reset();
    m_rules.reset();
    return false;
  }

  if (!m_engine->Start(error))
  {
    m_engine.reset();
    m_rules.reset();
    return false;
  }
  return true;
}

void ScriptGameRuntime::Stop()
{
  if (!m_engine)
  {
    return;
  }
  m_engine->Stop();
  m_store.Service(m_gameRunning, NowMs(), true);
  // The rules before the engine: they hold its game and its canvas.
  m_rules.reset();
  m_engine.reset();
  m_engineHost.reset();
}

void ScriptGameRuntime::OnSwitch(int number, uint8_t state)
{
  if (!m_engine)
  {
    return;
  }
  if (ProcessSwitchForRules(Parts(), number, state))
  {
    m_engine->SendSwitch(number, state);
  }
}

void ScriptGameRuntime::OnAdjustmentChanged(const std::string& name)
{
  const AdjustedMachineConfig adjusted = ApplyMachineAdjustments(m_store.adjustments, m_base);
  if (m_base.playfieldAssist)
  {
    std::lock_guard<std::mutex> lock(m_assistMutex);
    m_assist.SetTiltConfig(adjusted.tilt);
    m_assist.SetBallSaveConfig(adjusted.ballSave);
  }
  m_store.switchReport.SetThresholdGames(adjusted.switchReportGames);
  m_pendingConfig = std::make_unique<GameConfig>(adjusted.game);
  m_store.SaveAdjustments();
  m_store.adjustments.TakeDirty();
  if (m_rules)
  {
    NotifyAdjustmentChanged(*m_rules, name, m_store.adjustments.Get(name));
  }
}

void ScriptGameRuntime::Tick()
{
  if (!m_engine)
  {
    return;
  }

  // The game core as adjusted, once no game is running.
  if (m_pendingConfig && m_engine->Game().IsAttract())
  {
    m_engine->Game().SetConfig(*m_pendingConfig);
    m_pendingConfig.reset();
  }

  m_engine->Update();
  if (m_rules)
  {
    m_rules->Update();
  }
  if (m_engine->IsReady())
  {
    ServicePlayfieldAssist(Parts());
  }
  m_outputs.Service(*m_host);
  PublishScoreboardFacts();
  m_store.Service(m_gameRunning, NowMs(), false);
}

// Every 20 ms, as ppuc-pinmame does: nobody reads a score faster, and the feed
// only takes its lock when something differs.
void ScriptGameRuntime::PublishScoreboardFacts()
{
  scoreboard::Feed* feed = m_options.scoreboardFeed != nullptr ? m_options.scoreboardFeed : m_options.factsFeed;
  if (feed == nullptr)
  {
    return;
  }
  const uint64_t nowMs = NowMs();
  if (m_scoreboardPublished && nowMs - m_scoreboardPublishedMs < 20)
  {
    return;
  }
  m_scoreboardPublished = true;
  m_scoreboardPublishedMs = nowMs;
  CollectScoreboardFacts(m_engine->Game(), *feed, &m_scoreboardFacts);
  feed->Publish(m_scoreboardFacts);
}
