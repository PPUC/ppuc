#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "CoinDoor.h"
#include "io-boards/PPUCProtocolV2.h"
#include "runtime/ScriptGameRuntime.h"
#include "scoreboard/ScoreboardModel.h"
#include "tools/ToolsPage.h"
#include "vpxplugin/VpxMechs.h"
#include "vpxplugin/VpxServiceTools.h"

// A ROM-less PPUC game seen the way a Visual Pinball X table sees a VPinMAME
// controller: switches in, lamps, solenoids and GI out, as current states and
// as lists of what changed since the last look.
//
// The VPX plugin (PpucPlugin.cpp) binds this to the script class
// PPUC.Controller. Kept free of the plugin SDK so it can be tested on its own.
//
// Threads. The game runs on a thread of its own, ticking ScriptGameRuntime
// once a millisecond. Everything public is called from the table's script
// thread, except CopyDmdFrame, which a display consumer may call from anywhere.
//
// Numbering is the game's (PPUC's, which for a WPC conversion is the WPC
// numbering VPinMAME uses), with one exception: PPUC numbers GI strings from 1,
// VPinMAME from 0, so GI string n of the game is GIString(n - 1) here.
class VpxGameController final : public ScriptRuntimeHost
{
 public:
  struct Change
  {
    int number = 0;
    int value = 0;
  };

  using LogFn = std::function<void(bool error, const std::string& message)>;

  explicit VpxGameController(LogFn log = {});
  ~VpxGameController() override;

  VpxGameController(const VpxGameController&) = delete;
  VpxGameController& operator=(const VpxGameController&) = delete;

  // Folders that hold game folders, in the order they are searched: a game
  // named "trinity" is <folder>/trinity/, the first one with a game.yaml.
  void SetSearchFolders(std::vector<std::string> folders) { m_searchFolders = std::move(folders); }
  // A side-loaded game: this folder, whatever the game name. Empty: search.
  void SetGameFolder(std::string folder) { m_gameFolder = std::move(folder); }
  void SetGameName(const std::string& name) { m_gameName = name; }
  const std::string& GetGameName() const { return m_gameName; }
  // The game folder Run would use: the side-loaded one, else the first search
  // folder with one. Empty when there is none.
  std::string FindGameFolder() const;

  // Starts the game. False, with `error`, when no game folder is found or the
  // game does not start (a broken game.yaml, a rules script that fails).
  bool Run(std::string* error);
  void Stop();
  bool IsRunning() const { return m_thread.joinable(); }
  // A paused game stands still: no ticks, and its clock does not move.
  void SetPaused(bool paused);
  bool IsPaused() const { return m_paused.load(std::memory_order_acquire); }
  // VPX's game time, in seconds, that the game may not run past (the table's
  // Controller.TimeFence, set by core.vbs as PinMAME's is): the game's clock
  // waits at it, so the game runs on VPX's clock and stands still with it
  // (pause, lost focus, debugger). 0 or less: no fence, the game keeps its
  // own time.
  void SetTimeFence(double seconds);

  // ---- The table's side -------------------------------------------------
  void SetSwitch(int number, bool closed);
  bool GetSwitch(int number) const;
  // Switches the table sends under another number than the game's, read and
  // written under the game's: a pre-Fliptronic WPC table sends its flipper
  // buttons as 112/114 (WPC.vbs), which PinMAME hands the ROM as the
  // cabinet switches 11/12. Set before Run.
  void SetSwitchMap(std::map<int, int> map) { m_switchMap = std::move(map); }
  // The table's custom mechs (cvpmMech: Controller.Mech / GetMech), moved by
  // the game thread from the solenoids' states (VpxMechs.h).
  VpxMechs& Mechs() { return m_mechs; }
  // False while the rules have switched the coil's board-local fast-flip off
  // (ppuc.game.fastFlip). On the machine the boards then stop firing it from
  // its switch; in VPX the table's script has to: take a bumper's force, stop
  // a flipper from following its key (Trinity: tools/vpx_art.py, jets only).
  bool GetFastFlip(int coil) const;
  bool GetLamp(int number) const;
  bool GetSolenoid(int number) const;
  int GetGIString(int number) const;  // 0..8
  // The color a GI string shows now under its color program
  // (ppuc.setGiProgram), as VBScript's RGB(r, g, b) makes it, or
  // kLampColorConfigured for the table's own. Numbered as GIString, 0 for
  // string 1. Cycle and fade run on the game clock with the boards' own
  // arithmetic (ppuc::v2::GiProgramColorAt), so a fade changes on every poll.
  int GetGIColor(int number);
  // The color the rules gave a lamp's LEDs (ppuc.setLampColor), as VBScript's
  // RGB(r, g, b) makes it, so the table's script can assign it to a light's
  // Color; kLampColorConfigured while it has its own. On the machine the
  // boards paint the insert's LEDs; in VPX the table's script has to read it
  // (Trinity: tools/vpx_art.py).
  static constexpr int kLampColorConfigured = -1;
  int GetLampColor(int number) const;
  // Everything that changed since the last call, in order. A lamp or coil that
  // went on and off again in between is in the list twice, so a short pulse is
  // not lost between two polls of the table.
  // How the table wants output values (core.vbs sets Controller.SolMask(2)
  // from the table's UseVPMModSol): 0 on/off (lamps and solenoids 0/1, GI
  // levels 0-8); 1 modulated solenoids (solenoids 0/255); 2 physical outputs
  // (solenoids and lamps 0/255, GI 0-255). core.vbs divides by 255 then, so a
  // 1 would never count as on.
  void SetOutputMode(int mode) { m_outputMode = mode; }
  int OutputMode() const { return m_outputMode; }
  std::vector<Change> TakeChangedLamps();
  std::vector<Change> TakeChangedSolenoids();
  std::vector<Change> TakeChangedGIStrings();
  // Lamps whose color changed, with GetLampColor()'s value; only the latest
  // per lamp.
  std::vector<Change> TakeChangedLampColors();
  // GI strings whose color differs from what this last reported, with
  // GetGIColor()'s value.
  std::vector<Change> TakeChangedGIColors();

  // ---- The DMD ----------------------------------------------------------
  int DmdWidth() const { return m_dmdWidth; }
  int DmdHeight() const { return m_dmdHeight; }
  // Copies the newest frame, linear luminance 0..1 per dot, into `out` and
  // returns its id (0 before the first frame). Thread safe.
  unsigned int CopyDmdFrame(std::vector<float>& out) const;

  // ---- Sound commands and PUP triggers ----------------------------------
  // Where the rules' ppuc.soundCommand and ppuc.pupTrigger go: the plugin puts
  // them on VPX's plugin bus, for AltSound and PUP. Both are called on the game
  // thread. Set before Run.
  struct Media
  {
    // A sound command as the bytes the CPU board would write to sound board
    // `board`, in order.
    std::function<void(int board, const std::vector<uint32_t>& bytes)> soundBytes;
    // A PUP trigger: 'D' and an id, as the PUP pack's triggers.pup names it.
    std::function<void(char source, uint16_t id, uint8_t value)> trigger;
    // The coin door's UP (+1) or DOWN (-1) with the door open and the tools
    // closed: VPX's own volume. Absent: the buttons stay the game's.
    std::function<void(int direction)> volume;
    // The coin door notice's warning tone (tools/WarningTone.h) is due.
    std::function<void()> warningTone;
    // ppuc.playSound (a video mode's sounds): an audio file by its full path,
    // one at a time, the next replacing it. False: not played.
    std::function<bool(const std::string& path)> playFile;
  };
  void SetMedia(Media media) { m_media = std::move(media); }
  // The sound board generation the AltSound pack was recorded from
  // (AltSoundCommand::kGen*): how a sound command is split into bytes.
  void SetSoundHardware(uint64_t hardwareGen) { m_soundHardware = hardwareGen; }

  // ---- The scoreboard ---------------------------------------------------
  // The game folder's scoreboard/scoreboard.yaml, loaded by Run. A game without
  // one, or with a broken one (logged), plays without it. Valid from Run until
  // the next Run; the feed lives as long as this object, so a drawing thread
  // may hold it until Stop.
  bool HasScoreboard() const { return m_hasScoreboard; }
  const scoreboard::Layout& ScoreboardLayout() const { return m_scoreboardLayout; }
  const std::string& ScoreboardFolder() const { return m_scoreboardFolder; }
  scoreboard::Feed& ScoreboardFeed() { return m_scoreboardFeed; }

  // ---- The service tools --------------------------------------------------
  // PPUC's service menu (VpxServiceTools.h), opened with the coin door's
  // ENTER and drawn over the scoreboard. Which switches are the coin door's:
  // WPC's unless set (buttons 5 to 8, door 22). Set before Run.
  void SetCoinDoor(const CoinDoorButtons& buttons, int doorClosedSwitch);
  // What a WPC table sends (WPC.vbs): Escape, Down, Up and Enter are switches
  // 5 to 8, and 22 is closed while the coin door is.
  static CoinDoorButtons WpcCoinDoorButtons();
  static constexpr int kWpcCoinDoorClosedSwitch = 22;
  // Whether the host draws the tools page (ToolsFeed) over the scoreboard.
  // The tools are there only then, and only for a game with a scoreboard:
  // without a screen, ENTER stays the game's. Set before Run.
  void SetToolsScreen(bool shown) { m_toolsScreen = shown; }
  bool ToolsAvailable() const { return m_toolsScreen && m_hasScoreboard; }
  // What the tools show, for the thread that draws them. Valid as long as
  // this object.
  const tools::PageFeed& ToolsFeed() const { return m_tools.Feed(); }
  // The coin door, high power and volume notice (tools/ServiceNotice.h),
  // drawn over the scoreboard and the DMD. Its clock is the steady clock.
  // Valid as long as this object.
  const tools::ServiceNotice& Notice() const { return m_tools.Notice(); }

  // For tests: runs one tick on the caller's thread instead of the game
  // thread. Only valid when started with RunWithoutThread.
  bool RunWithoutThread(std::string* error, std::function<uint64_t()> clock);
  void TickForTest();

  // ScriptRuntimeHost. Called on the game thread.
  void DriveSolenoid(int number, uint8_t state) const override;
  void SetLamp(int number, uint8_t state) const override;
  void SetGi(int string, uint8_t level) override;
  void SetTiltInhibit(int number, uint8_t state) override;
  void SetFastFlip(int coil, uint8_t enabled) override;
  bool SetLampColor(int lamp, bool configured, uint32_t rgb) override;
  bool SetGiProgram(int string, const std::vector<uint32_t>& colors, const std::string& effect,
                    uint16_t periodMs) override;
  void OnDmdFrame(const uint8_t* data, int depth, int width, int height) override;
  bool PlaySound(const std::string& path) override;
  void Speak(const std::string& text) override;
  void Trigger(char source, uint16_t id, uint8_t value) override;
  bool SoundCommand(int board, uint32_t cmd) override;
  void Log(bool error, const std::string& message) override;

 private:
  struct Outputs
  {
    std::map<int, int> state;
    std::vector<Change> changes;
    void Set(int number, int value);
  };

  bool StartRuntime(std::string* error, std::function<uint64_t()> clock);
  void LoadScoreboard(const std::string& gameFolder);
  void ThreadMain();
  void DrainSwitches();
  void UpdateNotice(uint64_t nowMs);
  void OnToolsAdjustmentChanged(const std::string& name);
  void SetSolenoidLocked(int number, int value) const;
  uint64_t GameClockMs();

  LogFn m_log;
  std::vector<std::string> m_searchFolders;
  std::string m_gameFolder;
  std::string m_gameName;

  ScriptGameRuntime m_runtime;
  // The game thread's, as the adjustments are; after m_runtime, whose store
  // it edits.
  VpxServiceTools m_tools;
  bool m_toolsScreen = false;
  std::thread m_thread;
  std::atomic<bool> m_stop{false};
  std::atomic<bool> m_paused{false};

  // The game clock: steady time less the time spent paused, and less the
  // time it waited at the time fence.
  std::mutex m_clockMutex;
  uint64_t m_pausedSinceMs = 0;
  uint64_t m_pausedTotalMs = 0;
  bool m_hasFence = false;
  double m_fenceMs = 0.0;  // the fence, in VPX's game time
  int64_t m_fenceOffsetMs = 0;  // game clock less VPX's game time, set on the first fence

  mutable std::mutex m_switchMutex;
  std::vector<std::pair<int, bool>> m_switchQueue;
  std::map<int, bool> m_switches;
  std::map<int, int> m_switchMap;  // table number -> game number
  std::atomic<int> m_outputMode{0};
  VpxMechs m_mechs;
  std::function<uint64_t()> m_testClock;
  void UpdateMechs(uint64_t nowMs);

  // Mutable: InterceptorOutputs::Sink drives through const methods.
  mutable std::mutex m_outputMutex;
  mutable Outputs m_lamps;
  mutable Outputs m_solenoids;
  mutable Outputs m_gi;
  // The game-on solenoid is the flipper enable of a WPC table's fast flips
  // (vpmFlips): it is reported off while the game holds its tilt inhibit, so
  // the flippers die on a tilt as they do on the machine.
  int m_gameOnCoil = 0;
  mutable int m_gameOnRaw = 0;
  mutable bool m_tiltInhibit = false;
  // The coils whose fast-flip the rules switched off, see GetFastFlip.
  std::set<int> m_fastFlipOff;
  // Lamps with a color of their own, see GetLampColor; and the ones whose
  // color changed since the table last asked.
  std::map<int, int> m_lampColors;
  std::set<int> m_lampColorsChanged;
  // The GI strings' color programs (effect kGiEffectDefault: the table's own
  // colors), when each started on the game clock, and what the table was
  // last told.
  ppuc::v2::GiProgram m_giPrograms[ppuc::v2::kGiStrings];
  uint64_t m_giProgramStartMs[ppuc::v2::kGiStrings] = {};
  int m_giColorsReported[ppuc::v2::kGiStrings] = {-1, -1, -1, -1, -1};
  int GiColorLocked(int index, uint64_t nowMs) const;

  int m_dmdWidth = 128;
  int m_dmdHeight = 32;
  mutable std::mutex m_dmdMutex;
  std::vector<float> m_dmdFrame;
  unsigned int m_dmdFrameId = 0;

  Media m_media;
  uint64_t m_soundHardware = 0;
  bool m_reportedSoundError = false;

  bool m_hasScoreboard = false;
  scoreboard::Layout m_scoreboardLayout;
  std::string m_scoreboardFolder;
  scoreboard::Feed m_scoreboardFeed;

  bool m_reportedFatal = false;
};
