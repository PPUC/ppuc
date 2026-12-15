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
#include <array>
#include <atomic>
#include <climits>
#include <cstdarg>  // va_start in ScriptablePlugin.h's PSC_ERROR_IMPLEMENT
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

// Announced on a pause (vpinball's ControllerPlugin.h has it since the
// altsound-pause change; defined here for a VPX without it)
#ifndef CTLPI_ON_PAUSE_CHG_MSG
#define CTLPI_ON_PAUSE_CHG_MSG "OnPauseChanged:1"
typedef struct ControllerPauseMsg
{
  uint32_t endpointId;
  int paused;
} ControllerPauseMsg;
#endif
#include "plugins/LoggingPlugin.h"
#include "plugins/MsgPlugin.h"
#include "plugins/ScriptablePlugin.h"
#include "plugins/VPXPlugin.h"
#ifdef PPUC_VPX_SCOREBOARD
#include "vpxplugin/ScoreboardPainter.h"
#endif
#include "ScriptObject.h"
#include "tools/WarningTone.h"
#include "vpxplugin/SideLoad.h"
#include "vpxplugin/VpxGameController.h"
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

// The table paused or resumed the game (Controller.Pause, e.g. when the
// playfield window loses the focus): the media plugins bound to this
// controller pause with it. AltSound would otherwise play on while the
// game's clock stands still.
static void AnnouncePause(bool paused)
{
  if (msgApi == nullptr)
  {
    return;
  }
  const unsigned int onPauseChgId = msgApi->GetMsgID(CTLPI_NAMESPACE, CTLPI_ON_PAUSE_CHG_MSG);
  ControllerPauseMsg msg{.endpointId = endpointId, .paused = paused ? 1 : 0};
  msgApi->BroadcastMsg(endpointId, onPauseChgId, &msg);
  msgApi->ReleaseMsgID(onPauseChgId);
}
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

// Arguments for a call into another plugin's script object. A string points
// at the caller's own; the callee copies what it keeps.
static void MSGPIAPI KeepScriptString(ScriptString*) {}
static ScriptVariant IntArg(int value)
{
  ScriptVariant arg{};
  arg.vInt = value;
  return arg;
}
static ScriptVariant BoolArg(bool value)
{
  ScriptVariant arg{};
  arg.vBool = value ? 1 : 0;
  return arg;
}
static ScriptVariant StringArg(const string& value)
{
  ScriptVariant arg{};
  arg.vString = {KeepScriptString, const_cast<char*>(value.c_str())};
  return arg;
}
// A call to the hosted B2S server ("B2S backglass", below): false when none
// is hosted, or its build lacks the member.
static bool B2SForward(const char* name, std::initializer_list<const char*> argTypes,
                       std::initializer_list<ScriptVariant> args);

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
  // Set by controller.vbs when it took this object for B2S.Server. Kept; a
  // hosted B2S finds its file by the table's name ("B2S backglass").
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
  void SetPause(bool pause)
  {
    const bool wasPaused = m_game.IsPaused();
    m_game.SetPaused(pause);
    if (wasPaused != pause)
    {
      AnnouncePause(pause);
    }
  }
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

  // B2S.Server's calls. controller.vbs hands this object out as B2S.Server
  // too, sets B2SOn and turns every `DOF n, state` of the table into
  // B2SSetData (DOFPulse: 1 then 0). With a .directb2s beside the table the
  // plugin hosts B2S's own server (see "B2S backglass" below) and every call
  // goes on to it: it lights the backglass and broadcasts the B2S/
  // OnStateChange:1 events PUP's 'E' triggers listen to. Without one, the
  // data calls are broadcast as those events here, and the backglass-only
  // calls (illuminations by name, scores, reels, animations) have nothing to
  // go to.
  void B2SSetData(int id, int value)
  {
    if (!B2SForward("B2SSetData", {"int", "int"}, {IntArg(id), IntArg(value)})) QueueB2SData(id, value);
  }
  void B2SSetData(int id, const string& value)
  {
    if (!B2SForward("B2SSetData", {"int", "string"}, {IntArg(id), StringArg(value)}))
      QueueB2SData(id, std::atoi(value.c_str()));
  }
  void B2SSetData(const string& group, int value)
  {
    B2SForward("B2SSetData", {"string", "int"}, {StringArg(group), IntArg(value)});
  }
  void B2SSetData(const string& group, const string& value)
  {
    B2SForward("B2SSetData", {"string", "string"}, {StringArg(group), StringArg(value)});
  }
  void B2SPulseData(int id)
  {
    if (!B2SForward("B2SPulseData", {"int"}, {IntArg(id)}))
    {
      QueueB2SData(id, 1);
      QueueB2SData(id, 0);
    }
  }
  void B2SPulseData(const string& group) { B2SForward("B2SPulseData", {"string"}, {StringArg(group)}); }
  void B2SSetIllumination(const string& group, int value)
  {
    B2SForward("B2SSetIllumination", {"string", "int"}, {StringArg(group), IntArg(value)});
  }
  // B2S's fixed ids of the game-state lamps (B2SServer.h)
  void B2SSetPlayerUp(int value) { GameState("B2SSetPlayerUp", 30, value); }
  void B2SSetPlayerUp(int id, int value) { GameState("B2SSetPlayerUp", id, value, true); }
  void B2SSetCanPlay(int value) { GameState("B2SSetCanPlay", 31, value); }
  void B2SSetCanPlay(int id, int value) { GameState("B2SSetCanPlay", id, value, true); }
  void B2SSetBallInPlay(int value) { GameState("B2SSetBallInPlay", 32, value); }
  void B2SSetBallInPlay(int id, int value) { GameState("B2SSetBallInPlay", id, value, true); }
  void B2SSetTilt(int value) { GameState("B2SSetTilt", 33, value); }
  void B2SSetTilt(int id, int value) { GameState("B2SSetTilt", id, value, true); }
  void B2SSetMatch(int value) { GameState("B2SSetMatch", 34, value); }
  void B2SSetMatch(int id, int value) { GameState("B2SSetMatch", id, value, true); }
  void B2SSetGameOver(int value) { GameState("B2SSetGameOver", 35, value); }
  void B2SSetGameOver(int id, int value) { GameState("B2SSetGameOver", id, value, true); }
  void B2SSetShootAgain(int value) { GameState("B2SSetShootAgain", 36, value); }
  void B2SSetShootAgain(int id, int value) { GameState("B2SSetShootAgain", id, value, true); }
  // The backglass-only calls: only with a hosted B2S.
  void B2SSetScore(int display, int value)
  {
    B2SForward("B2SSetScore", {"int", "int"}, {IntArg(display), IntArg(value)});
  }
  void B2SSetScorePlayer(int player, int score)
  {
    B2SForward("B2SSetScorePlayer", {"int", "int"}, {IntArg(player), IntArg(score)});
  }
  void B2SSetScorePlayer1(int score) { B2SSetScorePlayer(1, score); }
  void B2SSetScorePlayer2(int score) { B2SSetScorePlayer(2, score); }
  void B2SSetScorePlayer3(int score) { B2SSetScorePlayer(3, score); }
  void B2SSetScorePlayer4(int score) { B2SSetScorePlayer(4, score); }
  void B2SSetScorePlayer5(int score) { B2SSetScorePlayer(5, score); }
  void B2SSetScorePlayer6(int score) { B2SSetScorePlayer(6, score); }
  void B2SSetScoreDigit(int digit, int value)
  {
    B2SForward("B2SSetScoreDigit", {"int", "int"}, {IntArg(digit), IntArg(value)});
  }
  void B2SSetReel(int digit, int value) { B2SForward("B2SSetReel", {"int", "int"}, {IntArg(digit), IntArg(value)}); }
  void B2SSetLED(int digit, int value) { B2SForward("B2SSetLED", {"int", "int"}, {IntArg(digit), IntArg(value)}); }
  void B2SSetLED(int digit, const string& value)
  {
    B2SForward("B2SSetLED", {"int", "string"}, {IntArg(digit), StringArg(value)});
  }
  void B2SSetLEDDisplay(int display, const string& text)
  {
    B2SForward("B2SSetLEDDisplay", {"int", "string"}, {IntArg(display), StringArg(text)});
  }
  void B2SSetCredits(int value) { B2SForward("B2SSetCredits", {"int"}, {IntArg(value)}); }
  void B2SSetCredits(int digit, int value)
  {
    B2SForward("B2SSetCredits", {"int", "int"}, {IntArg(digit), IntArg(value)});
  }
  void B2SStartAnimation(const string& name) { B2SForward("B2SStartAnimation", {"string"}, {StringArg(name)}); }
  void B2SStartAnimation(const string& name, bool playReverse)
  {
    B2SForward("B2SStartAnimation", {"string", "bool"}, {StringArg(name), BoolArg(playReverse)});
  }
  void B2SStartAnimationReverse(const string& name)
  {
    B2SForward("B2SStartAnimationReverse", {"string"}, {StringArg(name)});
  }
  void B2SStopAnimation(const string& name) { B2SForward("B2SStopAnimation", {"string"}, {StringArg(name)}); }
  void B2SStopAllAnimations() { B2SForward("B2SStopAllAnimations", {}, {}); }
  void B2SStartRotation() { B2SForward("B2SStartRotation", {}, {}); }
  void B2SStopRotation() { B2SForward("B2SStopRotation", {}, {}); }
  void B2SShowScoreDisplays() { B2SForward("B2SShowScoreDisplays", {}, {}); }
  void B2SHideScoreDisplays() { B2SForward("B2SHideScoreDisplays", {}, {}); }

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
  // A game-state call: to the hosted B2S, else broadcast as the 'E' event of
  // its id.
  static void GameState(const char* name, int id, int value, bool withId = false)
  {
    const bool forwarded = withId ? B2SForward(name, {"int", "int"}, {IntArg(id), IntArg(value)})
                                  : B2SForward(name, {"int"}, {IntArg(value)});
    if (!forwarded) QueueB2SData(id, value);
  }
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
// The B2S backglass beside the table (see "B2S backglass" below).
static void PublishOutputStates(VpxGameController& game);
static void WithdrawOutputStates();
static void HostB2S();
static void ReleaseB2S();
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
  if (fileStream != nullptr &&
      (spec.format != fileSpec.format || spec.channels != fileSpec.channels || spec.freq != fileSpec.freq))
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
// The backglass-only calls, for a hosted B2S
PSC_FUNCTION2(void, B2SSetScore, int, int)
PSC_FUNCTION2(void, B2SSetScorePlayer, int, int)
PSC_FUNCTION1(void, B2SSetScorePlayer1, int)
PSC_FUNCTION1(void, B2SSetScorePlayer2, int)
PSC_FUNCTION1(void, B2SSetScorePlayer3, int)
PSC_FUNCTION1(void, B2SSetScorePlayer4, int)
PSC_FUNCTION1(void, B2SSetScorePlayer5, int)
PSC_FUNCTION1(void, B2SSetScorePlayer6, int)
PSC_FUNCTION2(void, B2SSetScoreDigit, int, int)
PSC_FUNCTION2(void, B2SSetReel, int, int)
PSC_FUNCTION2(void, B2SSetLED, int, int)
PSC_FUNCTION2(void, B2SSetLED, int, string)
PSC_FUNCTION2(void, B2SSetLEDDisplay, int, string)
PSC_FUNCTION1(void, B2SSetCredits, int)
PSC_FUNCTION2(void, B2SSetCredits, int, int)
PSC_FUNCTION1(void, B2SStartAnimation, string)
PSC_FUNCTION2(void, B2SStartAnimation, string, bool)
PSC_FUNCTION1(void, B2SStartAnimationReverse, string)
PSC_FUNCTION1(void, B2SStopAnimation, string)
PSC_FUNCTION0(void, B2SStopAllAnimations)
PSC_FUNCTION0(void, B2SStartRotation)
PSC_FUNCTION0(void, B2SStopRotation)
PSC_FUNCTION0(void, B2SShowScoreDisplays)
PSC_FUNCTION0(void, B2SHideScoreDisplays)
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
  PublishOutputStates(m_game);
  HostB2S();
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
  ReleaseB2S();
  WithdrawOutputStates();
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
// B2S backglass
//
// A .directb2s beside the table is shown by VPX's B2S plugin, which makes its
// server -- the backglass and its renderer -- only when a table script creates
// "B2S.Server". That object is this plugin while it plays the table's game
// (ClaimControllers), so the plugin creates B2S's server itself, as
// ppuc-pinmame does (MediaPluginHost::EnsureB2SServer), and keeps it for the
// game. Its server finds the file by the table's name, or the folder's.
//
// What lights it: B2S binds a light to a ROM's lamp, solenoid or GI string
// through the CTLPI state sources of the controller that says which ROM it
// emulates. That is this plugin ("AltSound and PUP"), so the plugin publishes
// the game's lamps, solenoids and GI strings as those sources, numbered as
// the table's Controller.Lamp, .Solenoid and .GIString. The table's own
// B2S calls go on to the server (Controller above), and the game's scores and
// credits go to its score displays (B2SSetScorePlayer, B2SSetCredits).

static ScriptObject b2sServer;
// The B2S picture's size, as its renderer chose it last; 0: not drawn yet.
static float b2sSourceW = 0.f;
static float b2sSourceH = 0.f;
static bool b2sSyncScheduled = false;
static scoreboard::Snapshot b2sSnapshot;
static std::array<int64_t, 4> b2sSentScores{-1, -1, -1, -1};
static int64_t b2sSentCredits = -1;
static string TablePath();

static bool B2SHosted() { return b2sServer.IsValid(); }

static bool B2SForward(const char* name, std::initializer_list<const char*> argTypes,
                       std::initializer_list<ScriptVariant> args)
{
  if (!b2sServer.IsValid())
  {
    return false;
  }
  std::vector<ScriptVariant> values(args);
  return b2sServer.Call(name, argTypes, values.empty() ? nullptr : values.data());
}

// The file B2S's server will look for: <table>.directb2s, else <folder
// name>.directb2s, in the table's folder, either case (B2SServer::FindB2SFile).
static string B2SFileBesideTable()
{
  const std::filesystem::path table(TablePath());
  if (table.empty())
  {
    return {};
  }
  const std::filesystem::path dir = table.parent_path();
  const auto lower = [](string text)
  {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return std::tolower(c); });
    return text;
  };
  const string wanted[2] = {lower(table.stem().string() + ".directb2s"), lower(dir.filename().string() + ".directb2s")};
  std::error_code ec;
  string found[2];
  for (const auto& entry : std::filesystem::directory_iterator(dir, ec))
  {
    const string name = lower(entry.path().filename().string());
    for (int i = 0; i < 2; ++i)
    {
      if (name == wanted[i] && entry.is_regular_file(ec))
      {
        found[i] = entry.path().string();
      }
    }
  }
  return !found[0].empty() ? found[0] : found[1];
}

static void MSGPIAPI SyncB2S(void*);

static void HostB2S()
{
  if (b2sServer.IsValid() || scriptApi == nullptr)
  {
    return;
  }
  const string file = B2SFileBesideTable();
  if (file.empty())
  {
    return;
  }
  const ScriptClassDef* classDef = scriptApi->GetClassDef("B2S_Server");
  if (classDef == nullptr || classDef->CreateObject == nullptr)
  {
    LPI_LOGI_CPP("PPUC: " + file + " is not shown: VPX's B2S plugin is not enabled"s);
    return;
  }
  if (!b2sServer.Create(classDef))
  {
    LPI_LOGE_CPP("PPUC: B2S's server could not be created for "s + file);
    return;
  }
  LPI_LOGI_CPP("PPUC: B2S backglass " + file);
  b2sSentScores = {-1, -1, -1, -1};
  b2sSentCredits = -1;
  b2sSnapshot = {};
  if (!b2sSyncScheduled)
  {
    b2sSyncScheduled = true;
    msgApi->RunOnMainThread(endpointId, 0.0, SyncB2S, nullptr);
  }
}

static void ReleaseB2S()
{
  b2sServer.Release();
  b2sSourceW = b2sSourceH = 0.f;
}

// The game's scores and credits on the backglass's score displays, on the
// main thread (the server is not thread safe), 20 times a second.
static void MSGPIAPI SyncB2S(void*)
{
  if (!b2sServer.IsValid() || controller == nullptr || !controller->GetRunning())
  {
    b2sSyncScheduled = false;
    return;
  }
  const scoreboard::Feed& feed = controller->GameController().ScoreboardFeed();
  if (feed.ReadIfNewer(b2sSnapshot.version, &b2sSnapshot))
  {
    const scoreboard::Facts& facts = b2sSnapshot.facts;
    for (size_t i = 0; i < facts.scores.size(); ++i)
    {
      // B2S keeps an int: a score beyond that shows its largest.
      const int64_t score = static_cast<int64_t>(std::min<uint64_t>(facts.scores[i], INT_MAX));
      if (score != b2sSentScores[i])
      {
        b2sSentScores[i] = score;
        B2SForward("B2SSetScorePlayer", {"int", "int"},
                   {IntArg(static_cast<int>(i) + 1), IntArg(static_cast<int>(score))});
      }
    }
    if (facts.credits != b2sSentCredits)
    {
      b2sSentCredits = facts.credits;
      B2SForward("B2SSetCredits", {"int"}, {IntArg(facts.credits)});
    }
  }
  msgApi->RunOnMainThread(endpointId, 0.05, SyncB2S, nullptr);
}

// Lamps, solenoids and GI strings as CTLPI state sources. GetState is called
// from any thread; the controller's getters lock.
struct OutputStateRef
{
  int group;
  int number;
};
constexpr int kStateLamps = 255;     // 1..255: Controller.Lamp's numbers
constexpr int kStateSolenoids = 64;  // 1..64
constexpr int kStateGIStrings = 8;   // 0..7
static std::vector<OutputStateRef> outputStateRefs;
static std::vector<StateDef> outputStateDefs;
static std::atomic<VpxGameController*> outputStateGame{nullptr};
static std::unique_ptr<PinballPlugin::Controller::CtrlItemProvider<StateSrcId>> outputStateProvider;

static void MSGPIAPI GetOutputState(void* context, void* result)
{
  const auto* ref = static_cast<const OutputStateRef*>(context);
  float value = 0.f;
  if (VpxGameController* game = outputStateGame.load())
  {
    switch (ref->group)
    {
      case PMPI_GROUP_LAMP:
        value = game->GetLamp(ref->number) ? 1.f : 0.f;
        break;
      case PMPI_GROUP_SOLENOID:
        value = game->GetSolenoid(ref->number) ? 1.f : 0.f;
        break;
      case PMPI_GROUP_GI:
        value = static_cast<float>(std::clamp(game->GetGIString(ref->number), 0, 8)) / 8.f;
        break;
      default:
        break;
    }
  }
  *static_cast<float*>(result) = value;
}

static void PublishOutputStates(VpxGameController& game)
{
  if (!outputStateProvider)
  {
    outputStateProvider = std::make_unique<PinballPlugin::Controller::CtrlItemProvider<StateSrcId>>(
        msgApi, endpointId, CTLPI_STATE_GET_SRC_MSG, CTLPI_STATE_ON_SRC_CHG_MSG);
  }
  outputStateProvider->ClearItems();
  outputStateGame = &game;
  if (outputStateDefs.empty())
  {
    // Built once: the defs point into the refs, which never move after this.
    outputStateRefs.reserve(kStateLamps + kStateSolenoids + kStateGIStrings);
    for (int n = 1; n <= kStateLamps; ++n) outputStateRefs.push_back({PMPI_GROUP_LAMP, n});
    for (int n = 1; n <= kStateSolenoids; ++n) outputStateRefs.push_back({PMPI_GROUP_SOLENOID, n});
    for (int n = 0; n < kStateGIStrings; ++n) outputStateRefs.push_back({PMPI_GROUP_GI, n});
    for (OutputStateRef& ref : outputStateRefs)
    {
      StateDef def{};
      def.mappingId = static_cast<uint32_t>(ref.number);
      def.dataFormat = CTLPI_STATE_FORMAT_FLOAT;
      def.semanticType = CTLPI_STATE_TYPE_RELATIVE_BRIGHTNESS;
      def.callContext = &ref;
      def.GetState = GetOutputState;
      outputStateDefs.push_back(def);
    }
  }
  const auto source = [](int group, const char* name, const char* desc, int count, StateDef* defs)
  {
    StateSrcId src{};
    src.id.endpointId = endpointId;
    src.id.resId = static_cast<uint32_t>(group);
    src.name = name;
    src.desc = desc;
    src.nStates = static_cast<unsigned int>(count);
    src.stateDefs = defs;
    return src;
  };
  StateDef* defs = outputStateDefs.data();
  const std::vector<StateSrcId> sources{
      source(PMPI_GROUP_LAMP, "Lamps", "The PPUC game's lamps", kStateLamps, defs),
      source(PMPI_GROUP_SOLENOID, "Solenoids", "The PPUC game's solenoids", kStateSolenoids, defs + kStateLamps),
      source(PMPI_GROUP_GI, "Global Illumination", "The PPUC game's GI strings", kStateGIStrings,
             defs + kStateLamps + kStateSolenoids)};
  outputStateProvider->AddItems(sources);
}

static void WithdrawOutputStates()
{
  if (outputStateProvider)
  {
    outputStateProvider->ClearItems();
  }
  outputStateGame = nullptr;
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
// Another plugin's renderer in a rectangle
//
// VPX draws one renderer per window. To show PUP's scene videos in the
// scoreboard's window, or the B2S backglass around the scoreboard, this
// plugin's renderer runs theirs itself, with a copy of the render context
// whose drawing calls are moved and scaled from the source surface that
// renderer chose (srcWidth x srcHeight) into the rectangle.

struct SubRenderTarget
{
  VPXRenderContext2D* outer;
  float x, y, w, h;
};
static SubRenderTarget subTarget{};

static void MSGPIAPI SubDrawImage(VPXRenderContext2D* inner, VPXTexture texture, const float tintR, const float tintG,
                                  const float tintB, const float alpha, const float texX, const float texY,
                                  const float texW, const float texH, const float pivotX, const float pivotY,
                                  const float rotation, const float srcX, const float srcY, const float srcW,
                                  const float srcH)
{
  const float sx = subTarget.w / inner->srcWidth;
  const float sy = subTarget.h / inner->srcHeight;
  subTarget.outer->DrawImage(subTarget.outer, texture, tintR, tintG, tintB, alpha, texX, texY, texW, texH, pivotX,
                             pivotY, rotation, subTarget.x + srcX * sx, subTarget.y + srcY * sy, srcW * sx, srcH * sy);
}

static void MSGPIAPI SubDrawDisplay(VPXRenderContext2D* inner, VPXDisplayRenderStyle style, VPXTexture glassTex,
                                    const float glassTintR, const float glassTintG, const float glassTintB,
                                    const float glassRoughness, const float glassAreaX, const float glassAreaY,
                                    const float glassAreaW, const float glassAreaH, const float glassAmbientR,
                                    const float glassAmbientG, const float glassAmbientB, VPXTexture dispTex,
                                    const float dispTintR, const float dispTintG, const float dispTintB,
                                    const float brightness, const float alpha, const float dispPadL,
                                    const float dispPadT, const float dispPadR, const float dispPadB, const float srcX,
                                    const float srcY, const float srcW, const float srcH)
{
  const float sx = subTarget.w / inner->srcWidth;
  const float sy = subTarget.h / inner->srcHeight;
  subTarget.outer->DrawDisplay(subTarget.outer, style, glassTex, glassTintR, glassTintG, glassTintB, glassRoughness,
                               glassAreaX, glassAreaY, glassAreaW, glassAreaH, glassAmbientR, glassAmbientG,
                               glassAmbientB, dispTex, dispTintR, dispTintG, dispTintB, brightness, alpha, dispPadL,
                               dispPadT, dispPadR, dispPadB, subTarget.x + srcX * sx, subTarget.y + srcY * sy,
                               srcW * sx, srcH * sy);
}

static void MSGPIAPI SubDrawSegDisplay(VPXRenderContext2D* inner, VPXSegDisplayRenderStyle style,
                                       VPXSegDisplayHint shapeHint, VPXTexture glassTex, const float glassTintR,
                                       const float glassTintG, const float glassTintB, const float glassRoughness,
                                       const float glassAreaX, const float glassAreaY, const float glassAreaW,
                                       const float glassAreaH, const float glassAmbientR, const float glassAmbientG,
                                       const float glassAmbientB, SegElementType type, const float* state,
                                       const float dispTintR, const float dispTintG, const float dispTintB,
                                       const float brightness, const float alpha, const float dispPadL,
                                       const float dispPadT, const float dispPadR, const float dispPadB,
                                       const float srcX, const float srcY, const float srcW, const float srcH)
{
  const float sx = subTarget.w / inner->srcWidth;
  const float sy = subTarget.h / inner->srcHeight;
  subTarget.outer->DrawSegDisplay(subTarget.outer, style, shapeHint, glassTex, glassTintR, glassTintG, glassTintB,
                                  glassRoughness, glassAreaX, glassAreaY, glassAreaW, glassAreaH, glassAmbientR,
                                  glassAmbientG, glassAmbientB, type, state, dispTintR, dispTintG, dispTintB,
                                  brightness, alpha, dispPadL, dispPadT, dispPadR, dispPadB, subTarget.x + srcX * sx,
                                  subTarget.y + srcY * sy, srcW * sx, srcH * sy);
}

// Runs `renderer` into (x, y, w, h) of ctx, whose source surface must be its
// output surface, as the renderer of `window` (a renderer draws what it shows
// there: PUP its Backglass screens, also when they go into the ScoreView
// window). True when it drew. *srcW, *srcH: the surface it chose.
static bool RenderInto(const AncillaryRendererDef& renderer, VPXRenderContext2D* ctx, VPXWindowId window, float x,
                       float y, float w, float h, float* srcW = nullptr, float* srcH = nullptr)
{
  if (renderer.Render == nullptr || w <= 0.f || h <= 0.f)
  {
    return false;
  }
  VPXRenderContext2D inner = *ctx;
  inner.window = window;
  inner.srcWidth = w;
  inner.srcHeight = h;
  inner.outWidth = w;
  inner.outHeight = h;
  inner.DrawImage = SubDrawImage;
  inner.DrawDisplay = SubDrawDisplay;
  inner.DrawSegDisplay = SubDrawSegDisplay;
  const SubRenderTarget saved = subTarget;
  subTarget = {ctx, x, y, w, h};
  const bool drawn = renderer.Render(&inner, renderer.context) != 0;
  subTarget = saved;
  if (srcW != nullptr) *srcW = inner.srcWidth;
  if (srcH != nullptr) *srcH = inner.srcHeight;
  return drawn;
}

// PUP's and B2S's Backglass renderers, looked up again when the list changes.
static AncillaryRendererDef pupRenderer{};
static AncillaryRendererDef b2sRenderer{};
static bool auxRenderersStale = true;

static void MSGPIAPI OnAuxRendererChanged(const unsigned int, void*, void*) { auxRenderersStale = true; }

static void FindAuxRenderers()
{
  auxRenderersStale = false;
  const bool hadPup = pupRenderer.Render != nullptr;
  const bool hadB2S = b2sRenderer.Render != nullptr;
  pupRenderer = {};
  b2sRenderer = {};
  GetAncillaryRendererMsg msg{VPXWINDOW_Backglass, 0, 0, nullptr};
  msgApi->BroadcastMsg(endpointId, getAuxRendererMsgId, &msg);
  std::vector<AncillaryRendererDef> entries(msg.count);
  msg = {VPXWINDOW_Backglass, static_cast<unsigned int>(entries.size()), 0, entries.data()};
  msgApi->BroadcastMsg(endpointId, getAuxRendererMsgId, &msg);
  for (const AncillaryRendererDef& entry : entries)
  {
    if (entry.id != nullptr && entry.Render != nullptr && std::strcmp(entry.id, "PUP") == 0)
    {
      pupRenderer = entry;
    }
    else if (entry.id != nullptr && entry.Render != nullptr && std::strcmp(entry.id, "B2S") == 0)
    {
      b2sRenderer = entry;
    }
  }
  if (hadPup != (pupRenderer.Render != nullptr))
  {
    LPI_LOGI_CPP(pupRenderer.Render != nullptr ? "PPUC: PUP's Backglass renderer found"s
                                               : "PPUC: no PUP Backglass renderer"s);
  }
  if (hadB2S != (b2sRenderer.Render != nullptr))
  {
    LPI_LOGI_CPP(b2sRenderer.Render != nullptr ? "PPUC: B2S's Backglass renderer found"s
                                               : "PPUC: no B2S Backglass renderer"s);
  }
}

///////////////////////////////////////////////////////////////////////////////
// Scoreboard and backglass windows
//
// A game with a scoreboard/scoreboard.yaml shows its scoreboard in VPX.
// ScoreboardPainter draws it on a thread of its own into a picture of the
// layout's size; the renderer uploads a new picture when there is one and
// draws it as large as fits into its place, in the middle (black bars on a
// screen of another shape, as ppuc-pinmame does).
//
// Its place, with the setting ScoreboardPlace (Automatic by default):
// - no B2S beside the table: the Backglass window, as before;
// - a B2S, and the layout names its place on it (`backglass:` in
//   scoreboard.yaml): over the B2S, in that place -- the window the art
//   leaves for it, or a smaller board over the art;
// - a B2S, and no place on it: the ScoreView window, the cabinet's third
//   screen (playfield, backglass, scoreboard), and the B2S keeps the
//   Backglass window -- when VPX asks the plugin to draw there and the window
//   has about the board's shape; a DMD strip as the ScoreView, or none, leaves
//   the board on the backglass, over the B2S.
// With a B2S, this plugin's Backglass renderer draws it (RenderInto), so a
// cabinet only gives Priority.PPUC_Scoreboard the top priority on both
// windows, above PUP and B2S, which offer renderers on both.
//
// The scene videos of a PUP pack show through the scoreboard's window: this
// renderer draws PUP's Backglass first, into the scoreboard's rectangle, and
// the scoreboard over it with its window left transparent. The pack's
// screens.pup puts its video screen there (CustomPos in percent of the
// Backglass, scoreboard::PupCustomPos).

static const char* scoreboardPlaceValues[] = {"Automatic", "Scoreboard screen (ScoreView)", "On the backglass"};
MSGPI_ENUM_VAL_SETTING(scoreboardPlaceProp, "ScoreboardPlace", "Scoreboard Place",
                       "Where a PPUC game's scoreboard shows with a B2S backglass: automatic (on the B2S where the "
                       "game's layout has a place for it, else on the ScoreView screen when that has about the "
                       "board's shape, else on the backglass), the ScoreView screen, or on the backglass",
                       true, 0, 3, scoreboardPlaceValues, 0);

enum class BoardPlace
{
  None,
  Backglass,
  ScoreView
};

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

static bool ScoreboardRunning()
{
  return controller != nullptr && controller->GetRunning() && controller->Scoreboard().IsRunning();
}

// The scoreboard as large as fits into (x, y, w, h) of ctx, in the middle,
// with PUP's videos under its window. True when it drew.
static bool DrawScoreboardIn(VPXRenderContext2D* ctx, float x, float y, float w, float h)
{
  if (!ScoreboardRunning() || w <= 0.f || h <= 0.f)
  {
    return false;
  }
  VPXPluginAPI* vpxApi = nullptr;
  msgApi->BroadcastMsg(endpointId, getVpxApiMsgId, &vpxApi);
  if (vpxApi == nullptr)
  {
    return false;
  }
  ScoreboardPainter& painter = controller->Scoreboard();
  const int bw = painter.Width();
  const int bh = painter.Height();
  ++scoreboardRenders;
  const int next = scoreboardShown < 0 ? 0 : 1 - scoreboardShown;
  const bool due =
      scoreboardShown < 0 || (scoreboardRenders - scoreboardUpdatedAt[scoreboardShown] >= kScoreboardUpdateEvery &&
                              scoreboardRenders - scoreboardUpdatedAt[next] >= 2 * kScoreboardUpdateEvery);
  if (due && painter.TakeFrame(scoreboardFrame) && scoreboardFrame.size() == static_cast<size_t>(bw) * bh * 4)
  {
    // VPX decides once per texture whether it is opaque, and draws an opaque
    // one without blending; an update in place does not ask again (VPX's
    // BaseTexture::Update). The first pictures, before PUP plays, are opaque
    // (the idle picture fills the window), so later ones with the window left
    // open would draw it black. One pixel short of opaque keeps it blended.
    scoreboardFrame[3] = std::min<uint8_t>(scoreboardFrame[3], 254);
    vpxApi->UpdateTexture(&scoreboardTextures[next], bw, bh, VPXTEXFMT_sRGBA8, scoreboardFrame.data());
    scoreboardUpdatedAt[next] = scoreboardRenders;
    scoreboardShown = next;
  }
  VPXTexture scoreboardTexture = scoreboardShown < 0 ? nullptr : scoreboardTextures[scoreboardShown];
  if (scoreboardTexture == nullptr)
  {
    return false;  // nothing drawn yet: let another renderer have the window
  }
  const float scale = std::min(w / static_cast<float>(bw), h / static_cast<float>(bh));
  const float dw = static_cast<float>(bw) * scale;
  const float dh = static_cast<float>(bh) * scale;
  const float dx = x + (w - dw) * 0.5f;
  const float dy = y + (h - dh) * 0.5f;
  // Without PUP (no pack, nothing played yet) the idle picture fills the
  // window; the painter switches on the next picture.
  // Under a video mode PUP is not drawn: the mode covers its window.
  if (auxRenderersStale)
  {
    FindAuxRenderers();
  }
  if (!painter.VideoActive() && RenderInto(pupRenderer, ctx, VPXWINDOW_Backglass, dx, dy, dw, dh) && !pupShown)
  {
    pupShown = true;
    LPI_LOGI_CPP("PPUC: PUP's videos show through the scoreboard's window"s);
  }
  painter.SetFillWindow(!pupShown);
  ctx->DrawImage(ctx, scoreboardTexture, 1.f, 1.f, 1.f, 1.f,
                 // the whole picture
                 0.f, 0.f, static_cast<float>(bw), static_cast<float>(bh),
                 // not rotated
                 0.f, 0.f, 0.f,
                 // as large as fits, in the middle
                 dx, dy, dw, dh);
  return true;
}
#endif

#ifdef PPUC_VPX_SCOREBOARD
// The ScoreView window as VPX last asked the plugin to draw on it: its size,
// and when (SDL_GetTicks). VPX asks a renderer only when none ahead of it drew,
// so a ScoreView taken by another renderer, or none at all, is never seen.
static uint64_t scoreViewAskedMs = 0;
static float scoreViewW = 0.f;
static float scoreViewH = 0.f;
// How recently ScoreView must have asked to count as there.
static constexpr uint64_t kScoreViewSeenMs = 2000;
// How far the ScoreView window's shape may be from the board's (either way)
// to show the board: a 16:9 board suits 4:3 and 21:9, not a 4:1 DMD strip.
static constexpr float kScoreViewShapeTolerance = 1.6f;

// A ScoreView window the scoreboard can go to: VPX asks the plugin to draw
// there, and the window has about the board's shape.
static bool ScoreViewSuitsBoard()
{
  if (scoreViewAskedMs == 0 || SDL_GetTicks() - scoreViewAskedMs > kScoreViewSeenMs || scoreViewW <= 0.f ||
      scoreViewH <= 0.f)
  {
    return false;
  }
  const scoreboard::Layout& layout = controller->GameController().ScoreboardLayout();
  if (layout.width <= 0 || layout.height <= 0)
  {
    return false;
  }
  const float window = scoreViewW / scoreViewH;
  const float board = static_cast<float>(layout.width) / static_cast<float>(layout.height);
  return std::max(window / board, board / window) <= kScoreViewShapeTolerance;
}
#endif

static BoardPlace ScoreboardPlace()
{
#ifdef PPUC_VPX_SCOREBOARD
  // The automatic choice, made once per game: at the first time VPX asked the
  // plugin to draw on ScoreView, or after kScoreViewSeenMs without it. VPX's
  // windows can change while it runs (its in-game display settings put the
  // embedded ScoreView back to VPinballX.ini's 768x192 over the table's own
  // 800x450), and the board does not move when they do.
  static BoardPlace decided = BoardPlace::None;
  static uint64_t runningSinceMs = 0;
  if (!ScoreboardRunning())
  {
    decided = BoardPlace::None;
    runningSinceMs = 0;
    scoreViewAskedMs = 0;
    return BoardPlace::None;
  }
  if (runningSinceMs == 0)
  {
    runningSinceMs = SDL_GetTicks();
  }
  switch (scoreboardPlaceProp_Get())
  {
    case 1:
      return BoardPlace::ScoreView;
    case 2:
      return BoardPlace::Backglass;
    default:
      break;
  }
  // Automatic. Without a B2S, or with a place for the board on it, the
  // backglass. With a B2S and no place, the ScoreView window when it is a
  // screen for the board (VPX asks there, about the board's shape: a desktop's
  // embedded ScoreView, a cabinet's third screen), the B2S keeping the
  // backglass; otherwise over the B2S on the backglass (a cabinet with a DMD
  // strip as its ScoreView, or none).
  if (decided != BoardPlace::None)
  {
    return decided;
  }
  BoardPlace place = BoardPlace::Backglass;
  if (B2SHosted() && !controller->GameController().ScoreboardLayout().hasBackglassPlace && ScoreViewSuitsBoard())
  {
    place = BoardPlace::ScoreView;
  }
  // Decided once ScoreView was seen, or once it had the time to be; until
  // then the backglass stands in (the board has no frame yet anyway).
  const bool settled = scoreViewAskedMs != 0 || SDL_GetTicks() - runningSinceMs > kScoreViewSeenMs ||
                       controller->GameController().ScoreboardLayout().hasBackglassPlace;
  if (settled)
  {
    decided = place;
    LPI_LOGI_CPP("PPUC: scoreboard on the "s + (place == BoardPlace::ScoreView ? "ScoreView"s : "Backglass"s) +
                 " window (ScoreboardPlace Automatic; ScoreView " +
                 (scoreViewAskedMs == 0 ? "not seen"s
                                        : std::to_string(static_cast<int>(scoreViewW)) + "x" +
                                              std::to_string(static_cast<int>(scoreViewH))) +
                 (B2SHosted() ? ", a B2S"s : ", no B2S"s) + ")");
  }
  return place;
#else
  return BoardPlace::None;
#endif
}

// The Backglass window: the B2S, when there is one, and the scoreboard when
// its place is there.
static int MSGPIAPI RenderBackglass(VPXRenderContext2D* ctx, void*)
{
  if (controller == nullptr || !controller->GetRunning() || ctx->outWidth <= 0.f || ctx->outHeight <= 0.f)
  {
    return 0;
  }
  const BoardPlace place = ScoreboardPlace();
  ctx->srcWidth = ctx->outWidth;
  ctx->srcHeight = ctx->outHeight;
#ifdef PPUC_VPX_SCOREBOARD
  controller->Scoreboard().NoteAsked(ScoreboardPainter::kBackglass);
#endif
  if (!B2SHosted())
  {
#ifdef PPUC_VPX_SCOREBOARD
    if (place == BoardPlace::Backglass && DrawScoreboardIn(ctx, 0.f, 0.f, ctx->outWidth, ctx->outHeight))
    {
      controller->Scoreboard().NoteShown(ScoreboardPainter::kBackglass);
      return 1;
    }
    return 0;
#else
    return 0;
#endif
  }
  if (auxRenderersStale)
  {
    FindAuxRenderers();
  }
  // The B2S as large as fits, in the middle.
  float bx = 0.f, by = 0.f, bw = ctx->outWidth, bh = ctx->outHeight;
  if (b2sSourceW > 0.f && b2sSourceH > 0.f)
  {
    const float scale = std::min(ctx->outWidth / b2sSourceW, ctx->outHeight / b2sSourceH);
    bw = b2sSourceW * scale;
    bh = b2sSourceH * scale;
    bx = (ctx->outWidth - bw) * 0.5f;
    by = (ctx->outHeight - bh) * 0.5f;
  }
  float sourceW = 0.f, sourceH = 0.f;
  const bool b2sDrawn = RenderInto(b2sRenderer, ctx, VPXWINDOW_Backglass, bx, by, bw, bh, &sourceW, &sourceH);
  // B2S answers "drawn" while its file still loads, without choosing a
  // surface: its picture's size is known once it chose one.
  if (b2sDrawn && sourceW > 0.f && sourceH > 0.f && (sourceW != bw || sourceH != bh))
  {
    if (sourceW != b2sSourceW || sourceH != b2sSourceH)
    {
      LPI_LOGI_CPP("PPUC: B2S backglass drawn, its picture " + std::to_string(static_cast<int>(sourceW)) + "x" +
                   std::to_string(static_cast<int>(sourceH)) + ", the scoreboard " +
                   (place == BoardPlace::Backglass   ? "on it"s
                    : place == BoardPlace::ScoreView ? "on the ScoreView window"s
                                                     : "nowhere"s));
    }
    b2sSourceW = sourceW;
    b2sSourceH = sourceH;
  }
  bool boardDrawn = false;
#ifdef PPUC_VPX_SCOREBOARD
  if (place == BoardPlace::Backglass)
  {
    // Where the layout puts it on a B2S; without a place, a board half the
    // backglass's size at the bottom, in the middle.
    const scoreboard::Layout& layout = controller->GameController().ScoreboardLayout();
    const bool named = layout.hasBackglassPlace;
    const float px = named ? layout.backglassX : 25.f;
    const float py = named ? layout.backglassY : 50.f;
    const float pw = named ? layout.backglassW : 50.f;
    const float ph = named ? layout.backglassH : 50.f;
    boardDrawn = DrawScoreboardIn(ctx, bx + bw * px / 100.f, by + bh * py / 100.f, bw * pw / 100.f, bh * ph / 100.f);
    if (boardDrawn)
    {
      controller->Scoreboard().NoteShown(ScoreboardPainter::kBackglass);
    }
  }
#endif
  return b2sDrawn || boardDrawn ? 1 : 0;
}

// The ScoreView window: the scoreboard when its place is there.
static int MSGPIAPI RenderScoreView(VPXRenderContext2D* ctx, void*)
{
#ifdef PPUC_VPX_SCOREBOARD
  if (ScoreboardRunning())
  {
    controller->Scoreboard().NoteAsked(ScoreboardPainter::kScoreView);
    scoreViewAskedMs = SDL_GetTicks();
    scoreViewW = ctx->outWidth;
    scoreViewH = ctx->outHeight;
  }
  if (ScoreboardPlace() != BoardPlace::ScoreView || ctx->outWidth <= 0.f || ctx->outHeight <= 0.f)
  {
    return 0;
  }
  ctx->srcWidth = ctx->outWidth;
  ctx->srcHeight = ctx->outHeight;
  if (!DrawScoreboardIn(ctx, 0.f, 0.f, ctx->outWidth, ctx->outHeight))
  {
    return 0;
  }
  controller->Scoreboard().NoteShown(ScoreboardPainter::kScoreView);
  return 1;
#else
  (void)ctx;
  return 0;
#endif
}

// One id in both windows: VPX keeps a priority per window.
static AncillaryRendererDef backglassRenderer{"PPUC_Scoreboard", "PPUC Scoreboard",
                                              "The running PPUC game's scoreboard and its B2S backglass", nullptr,
                                              RenderBackglass};
static AncillaryRendererDef scoreViewRenderer{"PPUC_Scoreboard", "PPUC Scoreboard",
                                              "The running PPUC game's scoreboard, on a screen of its own", nullptr,
                                              RenderScoreView};

static void AddRenderer(GetAncillaryRendererMsg* msg, const AncillaryRendererDef& renderer)
{
  if (msg->count < msg->maxEntryCount)
  {
    msg->entries[msg->count] = renderer;
  }
  msg->count++;
}

// Both renderers are offered while there is something they may draw; each
// decides per frame (a changed ScoreboardPlace takes effect at once) and
// draws nothing where it has nothing, which leaves the window to the next.
// A game with a scoreboard has no DMD window: its scoreboard is where the game
// shows what a DMD would (its video modes among it), and a DMD standing in
// while the scoreboard is elsewhere or not drawn yet would show a game that
// is not there.
static void MSGPIAPI OnGetAuxRenderer(const unsigned int, void*, void* msgData)
{
  auto* msg = static_cast<GetAncillaryRendererMsg*>(msgData);
  if (controller == nullptr || !controller->GetRunning())
  {
    return;
  }
#ifdef PPUC_VPX_SCOREBOARD
  const bool scoreboard = controller->Scoreboard().IsRunning();
#else
  const bool scoreboard = false;
#endif
  if (msg->window == VPXWINDOW_ScoreView)
  {
    AddRenderer(msg, scoreboard ? scoreViewRenderer : dmdRenderer);
  }
  else if (msg->window == VPXWINDOW_Backglass && (scoreboard || B2SHosted()))
  {
    AddRenderer(msg, backglassRenderer);
  }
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
  msgApi->RegisterSetting(endpointId, &scoreboardPlaceProp);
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
  msgApi->SubscribeMsg(endpointId, auxRendererChangedMsgId, OnAuxRendererChanged, nullptr);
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
  msgApi->UnsubscribeMsg(auxRendererChangedMsgId, OnAuxRendererChanged, nullptr);
  pupRenderer = {};
  b2sRenderer = {};
  auxRenderersStale = true;
  if (b2sServer.IsValid())
  {
    // Its plugin may be unloaded already, and its code with it.
    b2sServer.Abandon();
  }
  WithdrawOutputStates();
  outputStateProvider = nullptr;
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
