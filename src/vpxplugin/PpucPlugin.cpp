// The PPUC plugin for Visual Pinball X.
//
// Runs a ROM-less PPUC game -- GameCore and its Lua rules -- where a table
// would otherwise run a ROM in PinMAME. The table creates "PPUC.Controller"
// instead of "VPinMAME.Controller" and keeps the rest of its script: the
// controller answers the same Switch/Lamp/Solenoid/GIString and Changed* calls
// core.vbs and the system scripts (WPC.VBS, ...) make.
//
// See docs/VPX_PLUGIN.md.

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

using std::string;
using namespace std::string_literals;

#include "pinmame/PinMAMEPlugin.h"
#include "plugins/ControllerPlugin.h"
#include "plugins/LoggingPlugin.h"
#include "plugins/MsgPlugin.h"
#include "plugins/ScriptablePlugin.h"
#include "plugins/VPXPlugin.h"
#ifdef PPUC_VPX_SCOREBOARD
#include "vpxplugin/ScoreboardPainter.h"
#endif
#include "vpxplugin/SideLoad.h"
#include "vpxplugin/VpxGameController.h"
#include "tools/WarningTone.h"
#ifdef PPUC_VPX_SCOREBOARD
#include "SDL3/SDL.h"
#endif
#ifdef PPUC_HAS_DR_MP3
// MP3 for ppuc.playSound: the single-file decoder SDL3_mixer carries
// (external/SDL3_mixer, fetched for ppuc-pinmame anyway).
#define DR_MP3_IMPLEMENTATION
#include "dr_mp3.h"
#endif
#include <cctype>
#include <map>

namespace PPUCPlugin
{

static const MsgPluginAPI* msgApi = nullptr;
static ScriptablePluginAPI* scriptApi = nullptr;
static uint32_t endpointId = 0;
static unsigned int getScriptApiMsgId = 0;
static unsigned int getVpxApiMsgId = 0;
static unsigned int onPluginLoadedMsgId = 0;
static unsigned int onGameEndMsgId = 0;

// The table being played side-loads a PPUC game (SideLoad.h): this plugin
// answers its VPinMAME.Controller and B2S.Server until the table ends.
static SideLoad sideLoad;
static bool tookOver = false;

LPI_IMPLEMENT_CPP

MSGPI_FOLDER_VAL_SETTING(gamesPathProp, "GamesPath", "PPUC Games Folder",
                         "Folder that holds PPUC game folders (each with a game.yaml and rules/)", true, "", 1024);

PSC_ERROR_IMPLEMENT(scriptApi);

///////////////////////////////////////////////////////////////////////////////
// Script objects

// VPinMAME's Games(name).Settings.Value(key): tables set ROM options through
// it. A PPUC game has none, so values are kept and ignored.
class GameSettings
{
 public:
  PSC_IMPLEMENT_REFCOUNT()
  int GetValue(const string&) const { return 0; }
  void SetValue(const string&, int) {}
};

class Game
{
 public:
  PSC_IMPLEMENT_REFCOUNT()
  explicit Game(string name) : m_name(std::move(name)) {}
  string GetName() const { return m_name; }
  string GetDescription() const { return m_name + " (PPUC)"; }
  bool GetIsSupported() const { return true; }
  GameSettings* GetSettings() const { return new GameSettings(); }

 private:
  string m_name;
};

// A (number, value) pair list as VBScript reads ChangedLamps & co: a 2D array
// of n rows by 2 columns.
struct ChangeList
{
  std::vector<VpxGameController::Change> changes;
};

static void QueueB2SData(int id, int value);  // B2S.Server's B2SSetData, below

class Controller
{
 public:
  PSC_IMPLEMENT_REFCOUNT()

  Controller();
  ~Controller();

  // Overall setup
  string GetVersion() const { return "03080000"; }  // core.vbs compares it against VPinMAME releases
  string GetGameName() const { return m_game.GetGameName(); }
  void SetGameName(const string& name) { m_game.SetGameName(name); }
  string GetROMName() const { return m_game.GetGameName(); }
  // Set by controller.vbs when it took this object for B2S.Server. A
  // side-loaded game has no B2S backglass; its scoreboard takes that place.
  string GetB2SName() const { return m_b2sName; }
  void SetB2SName(const string& name) { m_b2sName = name; }
  string GetTableName() const { return m_tableName; }
  void SetTableName(const string& name) { m_tableName = name; }
  bool GetIsPlugin() const { return true; }

  void Run() { Run(0, 0); }
  void Run(int32_t hwnd) { Run(hwnd, 0); }
  void Run(int32_t, int);
  void Stop();
  bool GetRunning() const { return m_game.IsRunning(); }
  VpxGameController& GameController() { return m_game; }
#ifdef PPUC_VPX_SCOREBOARD
  ScoreboardPainter& Scoreboard() { return m_scoreboard; }
#endif
  bool GetPause() const { return m_game.IsPaused(); }
  void SetPause(bool pause) { m_game.SetPaused(pause); }
  void SetTimeFence(double) {}  // the game keeps its own time

  // Machine state
  bool GetSwitch(int number) const { return m_game.GetSwitch(number); }
  void SetSwitch(int number, bool closed) { m_game.SetSwitch(number, closed); }
  bool GetLamp(int number) const { return m_game.GetLamp(number); }
  bool GetSolenoid(int number) const { return m_game.GetSolenoid(number); }
  // PPUC's own: false while the rules have the coil's fast-flip off.
  bool GetFastFlip(int coil) const { return m_game.GetFastFlip(coil); }
  int32_t GetGIString(int number) const { return m_game.GetGIString(number); }
  // PPUC's own: the color the rules gave a lamp's LEDs, as RGB(r, g, b), or -1
  // while it has the table's own (ppuc.setLampColor).
  int32_t GetLampColor(int number) const { return m_game.GetLampColor(number); }
  // PPUC's own: the color a GI string shows now under the rules' color
  // program (ppuc.setGiProgram), numbered as GIString, or -1 for the table's.
  int32_t GetGIColor(int number) { return m_game.GetGIColor(number); }
  ChangeList GetChangedLamps() { return {m_game.TakeChangedLamps()}; }
  ChangeList GetChangedSolenoids() { return {m_game.TakeChangedSolenoids()}; }
  ChangeList GetChangedGIStrings() { return {m_game.TakeChangedGIStrings()}; }
  ChangeList GetChangedLampColors() { return {m_game.TakeChangedLampColors()}; }
  ChangeList GetChangedGIColors() { return {m_game.TakeChangedGIColors()}; }
  // SolMask(0) and (1) mask solenoids in PinMAME and are kept, unused;
  // SolMask(2) is the output mode (VpxGameController::SetOutputMode).
  int32_t GetSolMask(int index) const { return index == 2 ? m_game.OutputMode() : m_solMask[index == 1 ? 1 : 0]; }
  void SetSolMask(int index, int32_t mask)
  {
    if (index == 2)
      m_game.SetOutputMode(mask);
    else
      m_solMask[index == 1 ? 1 : 0] = mask;
  }
  int32_t GetDip(int) const { return 0; }
  void SetDip(int, int32_t) {}
  // The table's custom mechs (core.vbs's cvpmMech), VpxMechs.h
  void SetMech(int index, int32_t value) { m_game.Mechs().Set(index, value); }
  int32_t GetGetMech(int number) const { return const_cast<Controller*>(this)->m_game.Mechs().Get(number); }
  Game* GetGames(const string& name) const { return new Game(name); }

  // B2S.Server's data calls. controller.vbs hands this object out as
  // B2S.Server too, sets B2SOn and turns every `DOF n, state` of the table
  // into B2SSetData (DOFPulse: 1 then 0). B2S's server broadcasts each one as
  // a B2S/OnStateChange:1 'E' event, which PUP's 'E' triggers listen to; so
  // does this one. A side-loaded game has no backglass: group names
  // (illuminations) and the backglass-only calls (scores, reels, animations)
  // are not taken.
  void B2SSetData(int id, int value) { QueueB2SData(id, value); }
  void B2SSetData(int id, const string& value) { QueueB2SData(id, std::atoi(value.c_str())); }
  void B2SSetData(const string&, int) {}
  void B2SSetData(const string&, const string&) {}
  void B2SPulseData(int id)
  {
    QueueB2SData(id, 1);
    QueueB2SData(id, 0);
  }
  void B2SPulseData(const string&) {}
  void B2SSetIllumination(const string&, int) {}
  // B2S's fixed ids of the game-state lamps (B2SServer.h)
  void B2SSetPlayerUp(int value) { QueueB2SData(30, value); }
  void B2SSetPlayerUp(int id, int value) { QueueB2SData(id, value); }
  void B2SSetCanPlay(int value) { QueueB2SData(31, value); }
  void B2SSetCanPlay(int id, int value) { QueueB2SData(id, value); }
  void B2SSetBallInPlay(int value) { QueueB2SData(32, value); }
  void B2SSetBallInPlay(int id, int value) { QueueB2SData(id, value); }
  void B2SSetTilt(int value) { QueueB2SData(33, value); }
  void B2SSetTilt(int id, int value) { QueueB2SData(id, value); }
  void B2SSetMatch(int value) { QueueB2SData(34, value); }
  void B2SSetMatch(int id, int value) { QueueB2SData(id, value); }
  void B2SSetGameOver(int value) { QueueB2SData(35, value); }
  void B2SSetGameOver(int id, int value) { QueueB2SData(id, value); }
  void B2SSetShootAgain(int value) { QueueB2SData(36, value); }
  void B2SSetShootAgain(int id, int value) { QueueB2SData(id, value); }

  // Options of VPinMAME's own window and emulation, which a PPUC game does not
  // have. Kept so the table's With Controller block runs unchanged.
  string GetSplashInfoLine() const { return m_splash; }
  void SetSplashInfoLine(const string& line) { m_splash = line; }
  bool GetHandleKeyboard() const { return false; }
  void SetHandleKeyboard(bool) {}
  int32_t GetHandleMechanics() const { return 0; }
  void SetHandleMechanics(int32_t) {}
  bool GetHidden() const { return true; }
  void SetHidden(bool) {}
  bool GetShowTitle() const { return false; }
  void SetShowTitle(bool) {}
  bool GetShowFrame() const { return false; }
  void SetShowFrame(bool) {}
  bool GetShowDMDOnly() const { return true; }
  void SetShowDMDOnly(bool) {}
  bool GetDoubleSize() const { return false; }
  void SetDoubleSize(bool) {}
  bool GetLockDisplay() const { return false; }
  void SetLockDisplay(bool) {}
  bool GetCabinetMode() const { return true; }
  void SetCabinetMode(bool) {}
  void ShowOptsDialog() {}
  void ShowOptsDialog(int32_t) {}

 private:
  void PublishDisplay();
  void WithdrawDisplay();
  static DisplayFrame MSGPIAPI GetRenderFrame(void* context);

  VpxGameController m_game;
#ifdef PPUC_VPX_SCOREBOARD
  ScoreboardPainter m_scoreboard;
#endif
  int32_t m_solMask[2] = {0, 0};
  string m_splash;
  string m_b2sName;
  string m_tableName;

  std::unique_ptr<PinballPlugin::Controller::CtrlItemProvider<DisplaySrcId>> m_displays;
  std::vector<float> m_publishedFrame;
  std::mutex m_publishedMutex;
};

static Controller* controller = nullptr;

// PUP drew in this game (see "Scoreboard window"). Sticky: VPX also calls the renderer for other
// surfaces (a flasher showing the Backglass), where PUP may not draw, and a
// painter following every answer swaps the idle picture in and out over the
// videos, many times a second.
static bool pupShown = false;

// The game as a ROM's media plugins see it (see "AltSound and PUP" below).
static void PublishGame(const string& gameName, uint64_t hardwareGen);
static void WithdrawGame();
static void LogMessage(bool error, const std::string& message);

// The coin door's UP and DOWN with the door open: VPX's own volume, the one its
// Volume Up and Down keys change and show ("Volume: 55%"). One press is the
// step the machine's tools take, 5%: five presses of VPX's 1% action. Input
// actions are driven on VPX's main thread only.
static constexpr int kVolumeStepPercent = 5;
static std::atomic<int> pendingVolumeSteps{0};

static void MSGPIAPI ApplyVolume(void*)
{
  const int steps = pendingVolumeSteps.exchange(0);
  if (steps == 0 || msgApi == nullptr)
  {
    return;
  }
  VPXPluginAPI* vpxApi = nullptr;
  msgApi->BroadcastMsg(endpointId, getVpxApiMsgId, &vpxApi);
  if (vpxApi == nullptr || vpxApi->SetInputState == nullptr)
  {
    return;
  }
  const uint64_t action = 1ULL << (steps > 0 ? VPXACTION_VolumeUp : VPXACTION_VolumeDown);
  for (int i = 0; i < std::abs(steps) * kVolumeStepPercent; ++i)
  {
    VPXInputState state{};
    state.actionMask = action;
    state.actionState = action;
    vpxApi->SetInputState(&state);
    state.actionMask = action;
    state.actionState = 0;
    vpxApi->SetInputState(&state);
  }
}

static void QueueVolume(int direction)
{
  if (msgApi == nullptr)
  {
    return;
  }
  // Scheduled once per press; ApplyVolume takes whatever is pending.
  pendingVolumeSteps += direction < 0 ? -1 : 1;
  msgApi->RunOnMainThread(endpointId, 0.0, ApplyVolume, nullptr);
}

// The coin door notice's tone, on an audio stream of its own on VPX's sound
// device. VPX's master volume does not reach it, as the machine's warning is
// not turned down with the music either.
#ifdef PPUC_VPX_SCOREBOARD
static std::mutex toneMutex;
static SDL_AudioStream* toneStream = nullptr;
static bool toneFailed = false;

static void PlayWarningTone()
{
  std::lock_guard<std::mutex> lock(toneMutex);
  if (toneFailed)
  {
    return;
  }
  constexpr int kRate = 44100;
  if (toneStream == nullptr)
  {
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO))
    {
      toneFailed = true;
      LogMessage(true, std::string("Coin door tone: no audio: ") + SDL_GetError());
      return;
    }
    const SDL_AudioSpec spec{SDL_AUDIO_S16, 1, kRate};
    toneStream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (toneStream == nullptr)
    {
      toneFailed = true;
      LogMessage(true, std::string("Coin door tone: no audio stream: ") + SDL_GetError());
      SDL_QuitSubSystem(SDL_INIT_AUDIO);
      return;
    }
    SDL_ResumeAudioStreamDevice(toneStream);
  }
  static const std::vector<int16_t> pcm = tools::WarningTonePcm(kRate);
  SDL_ClearAudioStream(toneStream);
  SDL_PutAudioStreamData(toneStream, pcm.data(), static_cast<int>(pcm.size() * sizeof(int16_t)));
}

static void CloseWarningTone()
{
  std::lock_guard<std::mutex> lock(toneMutex);
  if (toneStream != nullptr)
  {
    SDL_DestroyAudioStream(toneStream);
    toneStream = nullptr;
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
  }
  toneFailed = false;
}

// ppuc.playSound: a video mode's sounds (scoreboard/video/<mode>/), MP3 or
// WAV, one at a time on a stream of its own, the next replacing it - as
// ppuc-pinmame's effect lane plays them. Decoded once and kept.
static std::mutex fileMutex;
static SDL_AudioStream* fileStream = nullptr;
static SDL_AudioSpec fileSpec{};
static std::map<std::string, std::pair<SDL_AudioSpec, std::vector<uint8_t>>> fileCache;

static bool DecodeFile(const std::string& path, SDL_AudioSpec* spec, std::vector<uint8_t>* pcm)
{
  std::string lower = path;
  std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return std::tolower(c); });
  if (lower.size() > 4 && lower.compare(lower.size() - 4, 4, ".wav") == 0)
  {
    Uint8* data = nullptr;
    Uint32 length = 0;
    if (!SDL_LoadWAV(path.c_str(), spec, &data, &length))
    {
      return false;
    }
    pcm->assign(data, data + length);
    SDL_free(data);
    return true;
  }
#ifdef PPUC_HAS_DR_MP3
  if (lower.size() > 4 && lower.compare(lower.size() - 4, 4, ".mp3") == 0)
  {
    drmp3_config config{};
    drmp3_uint64 frames = 0;
    drmp3_int16* data = drmp3_open_file_and_read_pcm_frames_s16(path.c_str(), &config, &frames, nullptr);
    if (data == nullptr)
    {
      return false;
    }
    *spec = SDL_AudioSpec{SDL_AUDIO_S16, static_cast<int>(config.channels), static_cast<int>(config.sampleRate)};
    const auto* bytes = reinterpret_cast<const uint8_t*>(data);
    pcm->assign(bytes, bytes + frames * config.channels * sizeof(drmp3_int16));
    drmp3_free(data, nullptr);
    return true;
  }
#endif
  return false;
}

static bool PlayFile(const std::string& path)
{
  std::lock_guard<std::mutex> lock(fileMutex);
  auto it = fileCache.find(path);
  if (it == fileCache.end())
  {
    SDL_AudioSpec spec{};
    std::vector<uint8_t> pcm;
    if (!DecodeFile(path, &spec, &pcm))
    {
      LogMessage(true, "playSound: cannot decode " + path + " (MP3 or WAV)");
      return false;
    }
    it = fileCache.emplace(path, std::make_pair(spec, std::move(pcm))).first;
  }
  const SDL_AudioSpec& spec = it->second.first;
  if (fileStream != nullptr && (spec.format != fileSpec.format || spec.channels != fileSpec.channels ||
                                spec.freq != fileSpec.freq))
  {
    SDL_DestroyAudioStream(fileStream);
    fileStream = nullptr;
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
  }
  if (fileStream == nullptr)
  {
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO))
    {
      LogMessage(true, std::string("playSound: no audio: ") + SDL_GetError());
      return false;
    }
    fileStream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (fileStream == nullptr)
    {
      LogMessage(true, std::string("playSound: no audio stream: ") + SDL_GetError());
      SDL_QuitSubSystem(SDL_INIT_AUDIO);
      return false;
    }
    fileSpec = spec;
    SDL_ResumeAudioStreamDevice(fileStream);
  }
  SDL_ClearAudioStream(fileStream);
  const auto& pcm = it->second.second;
  SDL_PutAudioStreamData(fileStream, pcm.data(), static_cast<int>(pcm.size()));
  return true;
}

static void CloseFiles()
{
  std::lock_guard<std::mutex> lock(fileMutex);
  if (fileStream != nullptr)
  {
    SDL_DestroyAudioStream(fileStream);
    fileStream = nullptr;
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
  }
  fileCache.clear();
}
#else
static void PlayWarningTone() {}
static void CloseWarningTone() {}
static bool PlayFile(const std::string&) { return false; }
static void CloseFiles() {}
#endif

static void QueueSoundBytes(int board, const std::vector<uint32_t>& bytes);
static void QueueTrigger(char source, uint16_t id, uint8_t value);

// The DMD on VPX's ScoreView window and the scoreboard on its Backglass window
// (see "DMD window" and "Scoreboard window" below).
static void AnnounceRenderers();
static void ReleaseDmdTexture();
static void ReleaseScoreboardTexture();
// The game's and the scoreboard's messages, from their threads.
static void LogMessage(bool error, const std::string& message)
{
  if (error)
  {
    LPI_LOGE_CPP(message);
  }
  else
  {
    LPI_LOGI_CPP(message);
  }
}

#define PSC_VAR_SET_PPUC_GameSettings(variant, value) PSC_VAR_SET_object(GameSettings, variant, value)
PSC_CLASS_START(PPUC_GameSettings, GameSettings)
PSC_PROP_RW_ARRAY1(int, Value, string)
PSC_CLASS_END()

#define PSC_VAR_SET_PPUC_Game(variant, value) PSC_VAR_SET_object(Game, variant, value)
PSC_CLASS_START(PPUC_Game, Game)
PSC_PROP_R(string, Name)
PSC_PROP_R(string, Description)
PSC_PROP_R(bool, IsSupported)
PSC_PROP_R(PPUC_GameSettings, Settings)
PSC_CLASS_END()

// ChangedLamps & co: an n x 2 array of int32, (number, value) per row, as
// VPinMAME returns them.
PSC_ARRAY2(PPUC_ChangeArray, int32, 0, 0)

static void SetChangeArray(ScriptVariant& variant, const ChangeList& list)
{
  const std::vector<VpxGameController::Change>& vec = list.changes;
  ScriptArray* array =
      static_cast<ScriptArray*>(malloc(sizeof(ScriptArray) + 2 * sizeof(int) + vec.size() * 2 * sizeof(int32_t)));
  array->Release = [](ScriptArray* me) { free(me); };
  array->lengths[0] = static_cast<unsigned int>(vec.size());
  array->lengths[1] = 2;
  int32_t* data = reinterpret_cast<int32_t*>(&array->lengths[2]);
  for (const VpxGameController::Change& change : vec)
  {
    *data++ = change.number;
    *data++ = change.value;
  }
  variant.vArray = array;
}

#define PSC_PROP_R_CHANGES(name)                                            \
  members.push_back({{#name},                                               \
                     {"PPUC_ChangeArray"},                                  \
                     0,                                                     \
                     {},                                                    \
                     [](void* me, int, ScriptVariant*, ScriptVariant* pRet) \
                     { SetChangeArray(*pRet, static_cast<_BindedClass*>(me)->Get##name()); }});

PSC_CLASS_START(PPUC_Controller, Controller)
// Overall setup
PSC_PROP_R(string, Version)
PSC_PROP_RW(string, GameName)
PSC_PROP_R(string, ROMName)
PSC_PROP_RW(string, B2SName)
PSC_PROP_RW(string, TableName)
PSC_PROP_R(bool, IsPlugin)
PSC_PROP_RW(string, SplashInfoLine)
PSC_PROP_RW(bool, HandleKeyboard)
PSC_PROP_RW(int32, HandleMechanics)
PSC_PROP_RW_ARRAY1(int32, SolMask, int)
// Run/Pause/Stop
PSC_FUNCTION0(void, Run)
PSC_FUNCTION1(void, Run, int32)
PSC_FUNCTION2(void, Run, int32, int)
PSC_PROP_W(double, TimeFence)
PSC_PROP_R(bool, Running)
PSC_PROP_RW(bool, Pause)
PSC_FUNCTION0(void, Stop)
PSC_PROP_RW(bool, Hidden)
// Machine state
PSC_PROP_RW_ARRAY1(bool, Switch, int)
PSC_PROP_W_ARRAY1(int32, Mech, int)
PSC_PROP_R_ARRAY1(int32, GetMech, int)
PSC_PROP_R_ARRAY1(bool, Lamp, int)
PSC_PROP_R_ARRAY1(bool, Solenoid, int)
PSC_PROP_R_ARRAY1(bool, FastFlip, int)
PSC_PROP_R_ARRAY1(int32, GIString, int)
PSC_PROP_R_ARRAY1(int32, LampColor, int)
PSC_PROP_R_ARRAY1(int32, GIColor, int)
PSC_PROP_RW_ARRAY1(int32, Dip, int)
PSC_PROP_R_CHANGES(ChangedLamps)
PSC_PROP_R_CHANGES(ChangedSolenoids)
PSC_PROP_R_CHANGES(ChangedGIStrings)
PSC_PROP_R_CHANGES(ChangedLampColors)
PSC_PROP_R_CHANGES(ChangedGIColors)
PSC_PROP_R_ARRAY1(PPUC_Game, Games, string)
// B2S.Server's data calls (controller.vbs's DOF)
PSC_FUNCTION2(void, B2SSetData, int, int)
PSC_FUNCTION2(void, B2SSetData, int, string)
PSC_FUNCTION2(void, B2SSetData, string, int)
PSC_FUNCTION2(void, B2SSetData, string, string)
PSC_FUNCTION1(void, B2SPulseData, int)
PSC_FUNCTION1(void, B2SPulseData, string)
PSC_FUNCTION2(void, B2SSetIllumination, string, int)
PSC_FUNCTION1(void, B2SSetPlayerUp, int)
PSC_FUNCTION2(void, B2SSetPlayerUp, int, int)
PSC_FUNCTION1(void, B2SSetCanPlay, int)
PSC_FUNCTION2(void, B2SSetCanPlay, int, int)
PSC_FUNCTION1(void, B2SSetBallInPlay, int)
PSC_FUNCTION2(void, B2SSetBallInPlay, int, int)
PSC_FUNCTION1(void, B2SSetTilt, int)
PSC_FUNCTION2(void, B2SSetTilt, int, int)
PSC_FUNCTION1(void, B2SSetMatch, int)
PSC_FUNCTION2(void, B2SSetMatch, int, int)
PSC_FUNCTION1(void, B2SSetGameOver, int)
PSC_FUNCTION2(void, B2SSetGameOver, int, int)
PSC_FUNCTION1(void, B2SSetShootAgain, int)
PSC_FUNCTION2(void, B2SSetShootAgain, int, int)
// VPinMAME window options, accepted and ignored
PSC_PROP_RW(bool, ShowTitle)
PSC_PROP_RW(bool, ShowFrame)
PSC_PROP_RW(bool, ShowDMDOnly)
PSC_PROP_RW(bool, DoubleSize)
PSC_PROP_RW(bool, LockDisplay)
PSC_PROP_RW(bool, CabinetMode)
PSC_FUNCTION0(void, ShowOptsDialog)
PSC_FUNCTION1(void, ShowOptsDialog, int32)
PSC_CLASS_END()

///////////////////////////////////////////////////////////////////////////////
// Controller

Controller::Controller()
    : m_game(LogMessage)
#ifdef PPUC_VPX_SCOREBOARD
      ,
      m_scoreboard(LogMessage)
#endif
{
  m_game.SetMedia({QueueSoundBytes, QueueTrigger, QueueVolume, PlayWarningTone, PlayFile});
}

Controller::~Controller()
{
  Stop();
  if (controller == this)
  {
    controller = nullptr;
  }
}

void Controller::Run(int32_t, int)
{
  if (m_game.IsRunning())
  {
    return;
  }

  if (tookOver)
  {
    // The table asks for its ROM by name; the side-load file says which game
    // plays instead, and optionally for which ROM only.
    const string asked = m_game.GetGameName();
    if (!sideLoad.rom.empty() && asked != sideLoad.rom)
    {
      const string error =
          sideLoad.file + " plays in place of ROM '" + sideLoad.rom + "', but the table asks for '" + asked + "'";
      LPI_LOGE_CPP("PPUC: " + error);
      PSC_FAIL("PPUC: %s", error.c_str());
      return;
    }
    m_game.SetGameFolder(sideLoad.gameFolder);
    m_game.SetSoundHardware(sideLoad.altsoundHardware);
    m_game.SetSwitchMap(sideLoad.switchMap);
    if (sideLoad.hasCoinDoorButtons || sideLoad.coinDoorClosedSwitch >= 0)
    {
      // What is not named stays WPC's.
      m_game.SetCoinDoor(
          sideLoad.hasCoinDoorButtons ? sideLoad.coinDoorButtons : VpxGameController::WpcCoinDoorButtons(),
          sideLoad.coinDoorClosedSwitch >= 0 ? sideLoad.coinDoorClosedSwitch
                                             : VpxGameController::kWpcCoinDoorClosedSwitch);
    }
  }
#ifdef PPUC_VPX_SCOREBOARD
  // The service tools are drawn over the scoreboard.
  m_game.SetToolsScreen(true);
#endif

  // Game folders: a ppuc/ folder beside the table first, so a table and its
  // game travel together, then the GamesPath setting.
  std::vector<std::string> folders;
  VPXPluginAPI* vpxApi = nullptr;
  msgApi->BroadcastMsg(endpointId, getVpxApiMsgId, &vpxApi);
  if (vpxApi != nullptr)
  {
    VPXTableInfo tableInfo{};
    vpxApi->GetTableInfo(&tableInfo);
    if (tableInfo.path != nullptr && tableInfo.path[0] != '\0')
    {
      folders.push_back((std::filesystem::path(tableInfo.path).parent_path() / "ppuc").string());
    }
  }
  folders.emplace_back(gamesPathProp_Get());
  m_game.SetSearchFolders(folders);

  std::string error;
  if (!m_game.Run(&error))
  {
    LPI_LOGE_CPP("PPUC: " + error);
    PSC_FAIL("PPUC: %s", error.c_str());
    return;
  }
  PublishDisplay();
  PublishGame(m_game.GetGameName(), tookOver ? sideLoad.altsoundHardware : 0);
#ifdef PPUC_VPX_SCOREBOARD
  if (m_game.HasScoreboard())
  {
    pupShown = false;
    m_scoreboard.Start(m_game.ScoreboardLayout(), m_game.ScoreboardFolder(), m_game.ScoreboardFeed(),
                       &m_game.ToolsFeed(), &m_game.Notice());
  }
#endif
  AnnounceRenderers();
}

void Controller::Stop()
{
  WithdrawGame();
  WithdrawDisplay();
#ifdef PPUC_VPX_SCOREBOARD
  m_scoreboard.Stop();  // before the game: it reads the game's feed
#endif
  m_game.Stop();
  CloseWarningTone();
  CloseFiles();
  AnnounceRenderers();
}

DisplayFrame MSGPIAPI Controller::GetRenderFrame(void* context)
{
  Controller* self = static_cast<Controller*>(context);
  std::lock_guard<std::mutex> lock(self->m_publishedMutex);
  const unsigned int frameId = self->m_game.CopyDmdFrame(self->m_publishedFrame);
  return {frameId, self->m_publishedFrame.data()};
}

void Controller::PublishDisplay()
{
  if (!m_displays)
  {
    m_displays = std::make_unique<PinballPlugin::Controller::CtrlItemProvider<DisplaySrcId>>(
        msgApi, endpointId, CTLPI_DISPLAY_GET_SRC_MSG, CTLPI_DISPLAY_ON_SRC_CHG_MSG);
  }
  {
    std::lock_guard<std::mutex> lock(m_publishedMutex);
    m_game.CopyDmdFrame(m_publishedFrame);
  }
  DisplaySrcId display{};
  display.id.endpointId = endpointId;
  display.id.resId = 0;
  display.width = static_cast<unsigned int>(m_game.DmdWidth());
  display.height = static_cast<unsigned int>(m_game.DmdHeight());
  display.hardware = CTLPI_DISPLAY_HARDWARE_NEON_PLASMA;
  display.callContext = this;
  display.frameFormat = CTLPI_DISPLAY_FORMAT_LUM32F;
  display.GetRenderFrame = &Controller::GetRenderFrame;
  m_displays->SetItem(display);
}

void Controller::WithdrawDisplay()
{
  if (m_displays)
  {
    m_displays->ClearItems();
  }
}

///////////////////////////////////////////////////////////////////////////////
// AltSound and PUP
//
// VPX's AltSound and PUP plugins play a ROM's packs. They bind to whichever
// controller says which ROM it emulates (a ControllerDef "pinmame::<rom>"),
// look for <table folder>/pinmame/altsound/<rom> and pupvideos/<rom>, and then
// listen: AltSound to the bytes the CPU board writes to the sound board
// (PMPI_EVT_ON_AUDIO_CMD), PUP to B2S state events ('D' triggers). For a
// side-loaded game that controller is this plugin, under the ROM name the table
// asked for; the rules' ppuc.soundCommand and ppuc.pupTrigger are those bytes
// and events, as ppuc-pinmame sends them (MediaPluginHost.cpp).
//
// The prefix is PinMAME's although no PinMAME runs: the game id names what is
// emulated and how it is exposed, and the packs are keyed by the ROM's name.

static unsigned int getMachineStateMsgId = 0;
static unsigned int onAudioCmdMsgId = 0;
static unsigned int b2sStateChangeMsgId = 0;
static std::unique_ptr<PinballPlugin::Controller::CtrlItemProvider<ControllerDef>> gameProvider;
static string publishedGameId;  // "pinmame::<rom>"; empty: none published
static string publishedRom;
static uint64_t publishedHardwareGen = 0;

// B2SPluginEventStream's "B2S"/"OnStateChange:1" payload, byte for byte.
struct B2SStateEvent
{
  uint8_t type;
  int32_t index;
  int32_t value;
};

// What the game thread asks for, broadcast on the main thread: the plugin bus
// belongs to it.
struct MediaEvent
{
  bool sound;  // a byte to sound board `a`, else a B2S event of type `a`
  uint32_t a;
  int32_t index;
  int32_t value;
};
static std::mutex mediaMutex;
static std::vector<MediaEvent> mediaQueue;
static bool mediaScheduled = false;

static void PublishGame(const string& gameName, uint64_t hardwareGen)
{
  if (gameName.empty())
  {
    return;
  }
  publishedRom = gameName;
  publishedGameId = string(PMPI_GAMEID_PREFIX) + gameName;
  publishedHardwareGen = hardwareGen;
  if (!gameProvider)
  {
    gameProvider = std::make_unique<PinballPlugin::Controller::CtrlItemProvider<ControllerDef>>(
        msgApi, endpointId, CTLPI_CONTROLLERS_GET_MSG, CTLPI_CONTROLLERS_ON_CHG_MSG);
  }
  gameProvider->SetItem({.endpointId = endpointId, .gameId = publishedGameId.c_str()});
}

static void WithdrawGame()
{
  if (gameProvider)
  {
    gameProvider->ClearItems();
  }
  publishedGameId.clear();
  publishedRom.clear();
  publishedHardwareGen = 0;
}

// AltSound asks before it reads a command: libaltsound pairs the bytes by the
// rules of the hardware generation. libpinmame answers only while it emulates.
static void MSGPIAPI OnGetMachineState(const unsigned int, void*, void* msgData)
{
  auto* msg = static_cast<PinMAMEMachineStateMsg*>(msgData);
  if (msg == nullptr || publishedGameId.empty())
  {
    return;
  }
  msg->version = 1;
  msg->game = publishedRom.c_str();
  msg->rom = publishedRom.c_str();
  msg->hardwareGen = publishedHardwareGen;
}

static void MSGPIAPI DispatchMedia(void*)
{
  std::vector<MediaEvent> events;
  {
    std::lock_guard<std::mutex> lock(mediaMutex);
    events.swap(mediaQueue);
    mediaScheduled = false;
  }
  if (msgApi == nullptr || publishedGameId.empty())
  {
    return;
  }
  for (const MediaEvent& event : events)
  {
    if (event.sound)
    {
      PinMAMEChildBoardEventMsg msg{.boardNo = event.a, .cmd = static_cast<uint32_t>(event.value)};
      msgApi->BroadcastMsg(endpointId, onAudioCmdMsgId, &msg);
    }
    else
    {
      B2SStateEvent msg{static_cast<uint8_t>(event.a), event.index, event.value};
      msgApi->BroadcastMsg(endpointId, b2sStateChangeMsgId, &msg);
    }
  }
}

// Called on the game thread (the rules) and on the main thread (the table's
// B2SSetData). On the main thread RunOnMainThread runs DispatchMedia at once,
// so it is called after the lock is released.
static void QueueMedia(const MediaEvent* events, size_t count)
{
  {
    std::lock_guard<std::mutex> lock(mediaMutex);
    if (msgApi == nullptr || mediaQueue.size() + count > 4096)
    {
      return;  // a main thread that stopped taking them: drop, do not grow
    }
    mediaQueue.insert(mediaQueue.end(), events, events + count);
    if (mediaScheduled)
    {
      return;
    }
    mediaScheduled = true;
  }
  msgApi->RunOnMainThread(endpointId, 0.0, DispatchMedia, nullptr);
}

static void QueueSoundBytes(int board, const std::vector<uint32_t>& bytes)
{
  std::vector<MediaEvent> events;
  events.reserve(bytes.size());
  for (const uint32_t byte : bytes)
  {
    events.push_back({true, static_cast<uint32_t>(board), 0, static_cast<int32_t>(byte)});
  }
  QueueMedia(events.data(), events.size());  // one queue: a pair is never split
}

static void QueueTrigger(char source, uint16_t id, uint8_t value)
{
  const MediaEvent event{false, static_cast<uint32_t>(static_cast<uint8_t>(source)), id, value};
  QueueMedia(&event, 1);
}

// The table's B2SSetData, as B2S's server broadcasts it: an 'E' event with the
// whole value. Queued like the rules' triggers, so the two keep their order.
static void QueueB2SData(int id, int value)
{
  const MediaEvent event{false, static_cast<uint32_t>('E'), id, value};
  QueueMedia(&event, 1);
}

///////////////////////////////////////////////////////////////////////////////
// DMD window
//
// A table that used VPinMAME's DMD window shows the DMD in VPX's ScoreView
// window, which an ancillary renderer draws. For a ROM that is B2S's, and only
// once the table created a B2S.Server -- which, for a side-loaded game, is this
// plugin. So the plugin draws its own DMD there, in VPX's DMD look.

static unsigned int getAuxRendererMsgId = 0;
static unsigned int auxRendererChangedMsgId = 0;
static VPXTexture dmdTexture = nullptr;
static std::vector<float> dmdFrame;
static unsigned int dmdFrameId = 0;

static int MSGPIAPI RenderDmd(VPXRenderContext2D* ctx, void*)
{
  if (controller == nullptr || !controller->GetRunning())
  {
    return 0;
  }
  VPXPluginAPI* vpxApi = nullptr;
  msgApi->BroadcastMsg(endpointId, getVpxApiMsgId, &vpxApi);
  if (vpxApi == nullptr)
  {
    return 0;
  }
  VpxGameController& game = controller->GameController();
  const unsigned int frameId = game.CopyDmdFrame(dmdFrame);
  if (dmdTexture == nullptr || frameId != dmdFrameId)
  {
    vpxApi->UpdateTexture(&dmdTexture, game.DmdWidth(), game.DmdHeight(), VPXTEXFMT_BW32F, dmdFrame.data());
    dmdFrameId = frameId;
  }
  const float w = static_cast<float>(game.DmdWidth());
  const float h = static_cast<float>(game.DmdHeight());
  ctx->srcWidth = w;
  ctx->srcHeight = h;
  // PPUC's DMD is an orange plasma display, as ScriptEngine renders it.
  ctx->DrawDisplay(ctx, VPXDMDStyle_Plasma,
                   // no glass
                   nullptr, 1.f, 1.f, 1.f, 0.f, 0.f, 0.f, 1.f, 1.f, 0.f, 0.f, 0.f,
                   // the dots: tint, brightness, alpha
                   dmdTexture, 1.f, 120.f / 255.f, 0.f, 1.f, 1.f,
                   // no padding
                   0.f, 0.f, 0.f, 0.f,
                   // the whole source area
                   0.f, 0.f, w, h);
  return 1;
}

static AncillaryRendererDef dmdRenderer{"PPUC_DMD", "PPUC DMD", "The DMD of the running PPUC game", nullptr, RenderDmd};

///////////////////////////////////////////////////////////////////////////////
// Scoreboard window
//
// A game with a scoreboard/scoreboard.yaml shows its scoreboard on VPX's
// Backglass window, where a ROM table has its B2S backglass. ScoreboardPainter
// draws it on a thread of its own into a picture of the layout's size; the
// renderer uploads a new picture when there is one and draws it as large as
// fits, in the middle (black bars on a screen of another shape, as
// ppuc-pinmame does).
//
// The scene videos of a PUP pack show through the scoreboard's window: VPX
// draws one renderer per window, so this one draws PUP's Backglass first, into
// the scoreboard's rectangle, and the scoreboard over it with its window left
// transparent. The pack's screens.pup puts its video screen there (CustomPos
// in percent of the Backglass, scoreboard::PupCustomPos). Give this renderer
// the higher Backglass priority in VPX (Priority.PPUC_Scoreboard), or PUP's
// own takes the window without the scoreboard.

#ifdef PPUC_VPX_SCOREBOARD
// Two textures, taken in turn, and a new picture at most every third frame:
// VPX uploads a texture after the frame that updated it, and a texture updated
// again before that is thrown away and made anew, which shows as a flicker
// while the board changes quickly (points and callouts over the videos).
static VPXTexture scoreboardTextures[2] = {nullptr, nullptr};
static int scoreboardShown = -1;  // the texture drawn; -1: none yet
static unsigned int scoreboardRenders = 0;
static unsigned int scoreboardUpdatedAt[2] = {0, 0};
constexpr unsigned int kScoreboardUpdateEvery = 3;
static std::vector<uint8_t> scoreboardFrame;

static AncillaryRendererDef pupRenderer{};
static bool pupRendererStale = true;
static VPXRenderContext2D* pupOuterCtx = nullptr;
static float pupOffsetX = 0.f;
static float pupOffsetY = 0.f;

static void MSGPIAPI OnAuxRendererChanged(const unsigned int, void*, void*) { pupRendererStale = true; }

static void FindPupRenderer()
{
  pupRendererStale = false;
  pupRenderer = {};
  GetAncillaryRendererMsg msg{VPXWINDOW_Backglass, 0, 0, nullptr};
  msgApi->BroadcastMsg(endpointId, getAuxRendererMsgId, &msg);
  std::vector<AncillaryRendererDef> entries(msg.count);
  msg = {VPXWINDOW_Backglass, static_cast<unsigned int>(entries.size()), 0, entries.data()};
  msgApi->BroadcastMsg(endpointId, getAuxRendererMsgId, &msg);
  for (const AncillaryRendererDef& entry : entries)
  {
    if (entry.id != nullptr && std::strcmp(entry.id, "PUP") == 0 && entry.Render != nullptr)
    {
      pupRenderer = entry;
    }
  }
}

// PUP draws into a surface of the scoreboard's size; moved to where it is.
static void MSGPIAPI PupDrawImage(VPXRenderContext2D*, VPXTexture texture, const float tintR, const float tintG,
                                  const float tintB, const float alpha, const float texX, const float texY,
                                  const float texW, const float texH, const float pivotX, const float pivotY,
                                  const float rotation, const float srcX, const float srcY, const float srcW,
                                  const float srcH)
{
  pupOuterCtx->DrawImage(pupOuterCtx, texture, tintR, tintG, tintB, alpha, texX, texY, texW, texH, pivotX, pivotY,
                         rotation, srcX + pupOffsetX, srcY + pupOffsetY, srcW, srcH);
}

// True when PUP drew something.
static bool RenderPupUnder(VPXRenderContext2D* ctx, float x, float y, float w, float h)
{
  if (pupRendererStale)
  {
    FindPupRenderer();
    LPI_LOGI_CPP(pupRenderer.Render != nullptr ? "PPUC: PUP's Backglass renderer found"s
                                               : "PPUC: no PUP Backglass renderer"s);
  }
  if (pupRenderer.Render == nullptr)
  {
    return false;
  }
  VPXRenderContext2D inner = *ctx;
  inner.srcWidth = w;
  inner.srcHeight = h;
  inner.outWidth = w;
  inner.outHeight = h;
  inner.DrawImage = PupDrawImage;
  pupOuterCtx = ctx;
  pupOffsetX = x;
  pupOffsetY = y;
  const bool drawn = pupRenderer.Render(&inner, pupRenderer.context) != 0;
  pupOuterCtx = nullptr;
  return drawn;
}

static int MSGPIAPI RenderScoreboard(VPXRenderContext2D* ctx, void*)
{
  if (controller == nullptr || !controller->GetRunning() || !controller->Scoreboard().IsRunning())
  {
    return 0;
  }
  VPXPluginAPI* vpxApi = nullptr;
  msgApi->BroadcastMsg(endpointId, getVpxApiMsgId, &vpxApi);
  if (vpxApi == nullptr)
  {
    return 0;
  }
  ScoreboardPainter& painter = controller->Scoreboard();
  const int w = painter.Width();
  const int h = painter.Height();
  ++scoreboardRenders;
  const int next = scoreboardShown < 0 ? 0 : 1 - scoreboardShown;
  const bool due =
      scoreboardShown < 0 || (scoreboardRenders - scoreboardUpdatedAt[scoreboardShown] >= kScoreboardUpdateEvery &&
                              scoreboardRenders - scoreboardUpdatedAt[next] >= 2 * kScoreboardUpdateEvery);
  if (due && painter.TakeFrame(scoreboardFrame) && scoreboardFrame.size() == static_cast<size_t>(w) * h * 4)
  {
    // VPX decides once per texture whether it is opaque, and draws an opaque
    // one without blending; an update in place does not ask again (VPX's
    // BaseTexture::Update). The first pictures, before PUP plays, are opaque
    // (the idle picture fills the window), so later ones with the window left
    // open would draw it black. One pixel short of opaque keeps it blended.
    scoreboardFrame[3] = std::min<uint8_t>(scoreboardFrame[3], 254);
    vpxApi->UpdateTexture(&scoreboardTextures[next], w, h, VPXTEXFMT_sRGBA8, scoreboardFrame.data());
    scoreboardUpdatedAt[next] = scoreboardRenders;
    scoreboardShown = next;
  }
  VPXTexture scoreboardTexture = scoreboardShown < 0 ? nullptr : scoreboardTextures[scoreboardShown];
  if (scoreboardTexture == nullptr || ctx->outWidth <= 0.f || ctx->outHeight <= 0.f)
  {
    return 0;  // nothing drawn yet: let another renderer have the window
  }
  ctx->srcWidth = ctx->outWidth;
  ctx->srcHeight = ctx->outHeight;
  const float scale = std::min(ctx->outWidth / static_cast<float>(w), ctx->outHeight / static_cast<float>(h));
  const float dw = static_cast<float>(w) * scale;
  const float dh = static_cast<float>(h) * scale;
  // Without PUP (no pack, nothing played yet) the idle picture fills the
  // window; the painter switches on the next picture.
  // Under a video mode PUP is not drawn: the mode covers its window.
  if (!painter.VideoActive() &&
      RenderPupUnder(ctx, (ctx->outWidth - dw) * 0.5f, (ctx->outHeight - dh) * 0.5f, dw, dh) && !pupShown)
  {
    pupShown = true;
    LPI_LOGI_CPP("PPUC: PUP's videos show through the scoreboard's window"s);
  }
  painter.SetFillWindow(!pupShown);
  ctx->DrawImage(ctx, scoreboardTexture, 1.f, 1.f, 1.f, 1.f,
                 // the whole picture
                 0.f, 0.f, static_cast<float>(w), static_cast<float>(h),
                 // not rotated
                 0.f, 0.f, 0.f,
                 // as large as fits, in the middle
                 (ctx->outWidth - dw) * 0.5f, (ctx->outHeight - dh) * 0.5f, dw, dh);
  return 1;
}

static AncillaryRendererDef scoreboardRenderer{"PPUC_Scoreboard", "PPUC Scoreboard",
                                               "The scoreboard of the running PPUC game", nullptr, RenderScoreboard};
#endif

static void AddRenderer(GetAncillaryRendererMsg* msg, const AncillaryRendererDef& renderer)
{
  if (msg->count < msg->maxEntryCount)
  {
    msg->entries[msg->count] = renderer;
  }
  msg->count++;
}

static void MSGPIAPI OnGetAuxRenderer(const unsigned int, void*, void* msgData)
{
  auto* msg = static_cast<GetAncillaryRendererMsg*>(msgData);
  if (controller == nullptr || !controller->GetRunning())
  {
    return;
  }
  if (msg->window == VPXWINDOW_ScoreView)
  {
    AddRenderer(msg, dmdRenderer);
  }
#ifdef PPUC_VPX_SCOREBOARD
  else if (msg->window == VPXWINDOW_Backglass && controller->Scoreboard().IsRunning())
  {
    AddRenderer(msg, scoreboardRenderer);
  }
#endif
}

// Tells VPX the renderers on offer changed: a game started or stopped.
static void AnnounceRenderers()
{
  if (msgApi != nullptr && auxRendererChangedMsgId != 0)
  {
    msgApi->BroadcastMsg(endpointId, auxRendererChangedMsgId, nullptr);
  }
}

static void ReleaseDmdTexture()
{
  if (dmdTexture == nullptr)
  {
    return;
  }
  VPXPluginAPI* vpxApi = nullptr;
  msgApi->BroadcastMsg(endpointId, getVpxApiMsgId, &vpxApi);
  if (vpxApi != nullptr)
  {
    vpxApi->DeleteTexture(dmdTexture);
  }
  dmdTexture = nullptr;
  dmdFrameId = 0;
}

static void ReleaseScoreboardTexture()
{
#ifdef PPUC_VPX_SCOREBOARD
  VPXPluginAPI* vpxApi = nullptr;
  msgApi->BroadcastMsg(endpointId, getVpxApiMsgId, &vpxApi);
  for (VPXTexture& texture : scoreboardTextures)
  {
    if (texture != nullptr && vpxApi != nullptr)
    {
      vpxApi->DeleteTexture(texture);
    }
    texture = nullptr;
  }
  scoreboardShown = -1;
  scoreboardUpdatedAt[0] = scoreboardUpdatedAt[1] = 0;
  scoreboardFrame.clear();
#endif
}

///////////////////////////////////////////////////////////////////////////////
// Side-loading: taking over a table's own controller

static string TablePath()
{
  VPXPluginAPI* vpxApi = nullptr;
  msgApi->BroadcastMsg(endpointId, getVpxApiMsgId, &vpxApi);
  if (vpxApi == nullptr)
  {
    return {};
  }
  VPXTableInfo tableInfo{};
  vpxApi->GetTableInfo(&tableInfo);
  return tableInfo.path != nullptr ? string(tableInfo.path) : string();
}

// Claims the table's controllers. VPX rewrites the script's CreateObject calls
// for the overrides set when it loads the script, so this has to happen before
// that: at plugin load, which VPX does per table session, after the table and
// before its script. (VPXPI_EVT_ON_GAME_START comes after the script started.)
static void ClaimControllers()
{
  scriptApi->SetCOMObjectOverride("VPinMAME.Controller", PPUC_Controller_SCD);
  scriptApi->SetCOMObjectOverride("B2S.Server", PPUC_Controller_SCD);
}

// If <table>.ppuc.yaml lies beside the table being played, its controller is
// ours for this session.
static void CheckSideLoad()
{
  const string file = SideLoadFileFor(TablePath());
  std::error_code ec;
  if (file.empty() || !std::filesystem::is_regular_file(file, ec))
  {
    return;
  }
  string error;
  if (!LoadSideLoad(file, &sideLoad, &error))
  {
    LPI_LOGE_CPP("PPUC: " + error + "; the table runs its ROM");
    return;
  }
  ClaimControllers();
  tookOver = true;
  LPI_LOGI_CPP("PPUC: " + file + ": playing the PPUC game in " + sideLoad.gameFolder +
               (sideLoad.rom.empty() ? string() : " in place of " + sideLoad.rom));
}

// Hands the controllers back to whoever had them: PinMAME's and B2S's own
// classes when their plugins are loaded, else the COM objects of the system.
static void GiveBackControllers()
{
  if (!tookOver)
  {
    return;
  }
  scriptApi->SetCOMObjectOverride("VPinMAME.Controller", scriptApi->GetClassDef("PinMAME_Controller"));
  scriptApi->SetCOMObjectOverride("B2S.Server", scriptApi->GetClassDef("B2S_Server"));
  tookOver = false;
  sideLoad = SideLoad{};
}

// PinMAME and B2S set their overrides when they load. One that loads after this
// plugin would take the table back; claim it again.
static void MSGPIAPI OnPluginLoaded(const unsigned int, void*, void*)
{
  if (tookOver)
  {
    ClaimControllers();
  }
}

static void MSGPIAPI OnGameEnd(const unsigned int, void*, void*) { GiveBackControllers(); }

}  // namespace PPUCPlugin

///////////////////////////////////////////////////////////////////////////////
// Plugin lifecycle

using namespace PPUCPlugin;

MSGPI_EXPORT void MSGPIAPI PPUCPluginLoad(const uint32_t sessionId, const MsgPluginAPI* api)
{
  controller = nullptr;
  endpointId = sessionId;
  msgApi = api;

  LPISetup(endpointId, msgApi);
  msgApi->RegisterSetting(endpointId, &gamesPathProp);
  getVpxApiMsgId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_MSG_GET_API);

  getScriptApiMsgId = msgApi->GetMsgID(SCRIPTPI_NAMESPACE, SCRIPTPI_MSG_GET_API);
  msgApi->BroadcastMsg(endpointId, getScriptApiMsgId, &scriptApi);
  auto regLambda = [](ScriptClassDef* scd) { scriptApi->RegisterScriptClass(scd); };
  auto arrayLambda = [](ScriptArrayDef* sad) { scriptApi->RegisterScriptArrayType(sad); };
  RegisterPPUC_GameSettings(regLambda);
  RegisterPPUC_Game(regLambda);
  RegisterPPUC_ChangeArray(arrayLambda);
  RegisterPPUC_Controller(regLambda);
  PPUC_Controller_SCD->CreateObject = []()
  {
    // One game at a time: a table creating a second controller gets a fresh
    // one, and the old one stops when the table releases it.
    Controller* created = new Controller();
    controller = created;
    return static_cast<void*>(created);
  };
  scriptApi->SubmitTypeLibrary(endpointId);
  scriptApi->SetCOMObjectOverride("PPUC.Controller", PPUC_Controller_SCD);

  onPluginLoadedMsgId = msgApi->GetMsgID(MSGPI_NAMESPACE, MSGPI_EVT_ON_PLUGIN_LOADED);
  onGameEndMsgId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_GAME_END);
  msgApi->SubscribeMsg(endpointId, onPluginLoadedMsgId, OnPluginLoaded, nullptr);
  msgApi->SubscribeMsg(endpointId, onGameEndMsgId, OnGameEnd, nullptr);
  getAuxRendererMsgId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_MSG_GET_AUX_RENDERER);
  auxRendererChangedMsgId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_AUX_RENDERER_CHG);
  msgApi->SubscribeMsg(endpointId, getAuxRendererMsgId, OnGetAuxRenderer, nullptr);
#ifdef PPUC_VPX_SCOREBOARD
  msgApi->SubscribeMsg(endpointId, auxRendererChangedMsgId, OnAuxRendererChanged, nullptr);
#endif
  getMachineStateMsgId = msgApi->GetMsgID(PMPI_NAMESPACE, PMPI_GET_MACHINE_STATE);
  msgApi->SubscribeMsg(endpointId, getMachineStateMsgId, OnGetMachineState, nullptr);
  onAudioCmdMsgId = msgApi->GetMsgID(PMPI_NAMESPACE, PMPI_EVT_ON_AUDIO_CMD);
  b2sStateChangeMsgId = msgApi->GetMsgID("B2S", "OnStateChange:1");
  CheckSideLoad();
}

MSGPI_EXPORT void MSGPIAPI PPUCPluginUnload()
{
  if (controller != nullptr)
  {
    LPI_LOGE_CPP("PPUC Controller was not released before the plugin was unloaded"s);
    controller->Stop();
  }
  GiveBackControllers();
  WithdrawGame();
  gameProvider = nullptr;
  {
    std::lock_guard<std::mutex> lock(mediaMutex);
    mediaQueue.clear();
  }
  msgApi->FlushPendingCallbacks(endpointId);
  pendingVolumeSteps = 0;
  CloseWarningTone();
  CloseFiles();
  msgApi->UnsubscribeMsg(getMachineStateMsgId, OnGetMachineState, nullptr);
#ifdef PPUC_VPX_SCOREBOARD
  msgApi->UnsubscribeMsg(auxRendererChangedMsgId, OnAuxRendererChanged, nullptr);
  pupRenderer = {};
#endif
  msgApi->ReleaseMsgID(getMachineStateMsgId);
  msgApi->ReleaseMsgID(onAudioCmdMsgId);
  msgApi->ReleaseMsgID(b2sStateChangeMsgId);
  msgApi->UnsubscribeMsg(onPluginLoadedMsgId, OnPluginLoaded, nullptr);
  msgApi->UnsubscribeMsg(onGameEndMsgId, OnGameEnd, nullptr);
  msgApi->UnsubscribeMsg(getAuxRendererMsgId, OnGetAuxRenderer, nullptr);
  ReleaseDmdTexture();
  ReleaseScoreboardTexture();
  AnnounceRenderers();
  msgApi->ReleaseMsgID(getAuxRendererMsgId);
  msgApi->ReleaseMsgID(auxRendererChangedMsgId);
  auxRendererChangedMsgId = 0;
  msgApi->ReleaseMsgID(onPluginLoadedMsgId);
  msgApi->ReleaseMsgID(onGameEndMsgId);
  scriptApi->SetCOMObjectOverride("PPUC.Controller", nullptr);
  auto regLambda = [](ScriptClassDef* scd) { scriptApi->UnregisterScriptClass(scd); };
  auto arrayLambda = [](ScriptArrayDef* sad) { scriptApi->UnregisterScriptArrayType(sad); };
  UnregisterPPUC_Controller(regLambda);
  UnregisterPPUC_ChangeArray(arrayLambda);
  UnregisterPPUC_Game(regLambda);
  UnregisterPPUC_GameSettings(regLambda);
  msgApi->ReleaseMsgID(getScriptApiMsgId);
  msgApi->ReleaseMsgID(getVpxApiMsgId);
  scriptApi = nullptr;
  msgApi = nullptr;
}
