#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "GameEngine.h"
#include "dmd/DmdCanvas.h"
#include "dmd/DmdDefaultScreen.h"
#include "dmd/DmdRenderer.h"
#include "game/GameCore.h"

// The ROM-less engine: an electro-mechanical machine driven by GameCore and the
// DMD layer instead of by a game ROM.
//
// No thread. Start() loads configuration and reports ready but emits nothing;
// everything happens in Update(), on the main thread. That makes every sink
// invocation a strict subset of the contract libpinmame already imposes on the
// host, which is why all the shared subsystems -- the interceptor, ball search,
// the media host, translite -- work unchanged.

class ScriptEngine final : public GameEngine
{
 public:
  struct Options
  {
    std::string gameId;   // asset namespace; the game folder name when no ROM
    // PinMAME GEN_* value reported as the identity's hardwareGen. Nothing
    // emulates that hardware; it tells AltSound how the game's sound commands
    // are built (AltSoundHardware).
    uint64_t hardwareGen = 0;
    uint16_t dmdWidth = 128;
    uint16_t dmdHeight = 32;
    uint8_t dmdColorR = 255;
    uint8_t dmdColorG = 120;
    uint8_t dmdColorB = 0;
    bool debug = false;
  };

  // How GameCore's actions reach the machine. Injected rather than taking a
  // PPUC* so ScriptEngine stays testable and libppuc-free.
  struct MachineIo
  {
    std::function<void(int number, uint32_t durationMs)> pulseCoil;
    std::function<void(int number, uint8_t state)> setCoil;
    std::function<void(int number, uint8_t state)> setLamp;
    std::function<void(int string, uint8_t level)> setGi;
    // Asserts or releases the host-owned tilt inhibit switch. May be absent when
    // the machine has no inhibit switch configured, in which case tilt still
    // suppresses scoring but cannot drop a held flipper.
    std::function<void(int number, uint8_t state)> setTiltInhibit;
    // Switches a coil's board-local fast-flip off (0) or on (1) for the rules
    // (ppuc.game.fastFlip). Absent: the rules' calls change nothing.
    std::function<void(int coil, uint8_t enabled)> setFastFlip;
    std::function<void()> requestBallSearch;
  };

  ScriptEngine(Options options, GameConfig gameConfig, MachineIo io);
  ~ScriptEngine() override;

  // GameEngine
  void SetHost(GameEngineHost* pHost) override;
  bool Start(std::string& error) override;
  void Stop() override;
  bool IsReady() const override;
  bool TryGetIdentity(Identity* pIdentity) const override;
  void Update() override;
  void PollChangedLamps(std::vector<GameEngineOutputChange>& changes) override;
  void PollChangedGis(std::vector<GameEngineOutputChange>& changes) override;
  void SendSwitch(int number, uint8_t state) override;
  bool HasCapability(Capability capability) const override;
  // A service test froze the machine. Update() leaves GameCore alone -- no
  // timer runs, no action reaches the machine, no event reaches the rules --
  // and the DMD keeps its last frame, as PinMAME's does. Time stands still
  // only if the clock does too: the host pauses the clock it gave SetClock
  // (ppuc-pinmame's PausableClock). Switches are the host's to hold back. Any
  // thread; takes effect at the next Update().
  bool SetPaused(bool paused) override;
  bool IsPaused() const { return m_paused.load(std::memory_order_acquire); }

  // Exposed so the Lua layer and the host can reach the game and the display.
  GameCore& Game() { return m_game; }
  DmdCanvas& Canvas() { return m_canvas; }
  DmdDefaultScreen& DefaultScreen() { return m_defaultScreen; }

  // Invoked once per GameCore event, on the main thread, after the event has
  // been applied. This is where ScriptEngine hands events to Lua.
  using EventFn = std::function<void(const GameEvent&)>;
  void SetEventCallback(EventFn callback) { m_onEvent = std::move(callback); }

  // Drawn on top of the built-in screen on ticks that will actually flush.
  void SetDmdDrawCallback(std::function<void()> draw);
  void SetBuiltinScreenEnabled(bool enabled) { m_builtinScreen = enabled; }
  // PPUC's coin door, high power and volume notice, drawn over everything
  // else on the DMD while there is one (DmdDefaultScreen::DrawNotice), in the
  // language `language` returns. The notice's clock is the steady clock.
  // Must outlive the engine; nullptr: none.
  void SetServiceNotice(const tools::ServiceNotice* notice, std::function<std::string()> language)
  {
    m_notice = notice;
    m_noticeLanguage = std::move(language);
  }

  // One clock, milliseconds, for the game and the DMD's frame pacing. A host
  // that drives time itself (a simulator, a test) sets it before Start().
  void SetClock(std::function<uint64_t()> clock);

 private:
  void ApplyActions();
  void DispatchEvents();

  Options m_options;
  MachineIo m_io;
  GameEngineHost* m_pHost = nullptr;
  GameCore m_game;
  DmdCanvas m_canvas;
  DmdRenderer m_renderer;
  DmdDefaultScreen m_defaultScreen;
  std::unique_ptr<DmdSink> m_sink;
  EventFn m_onEvent;
  std::function<void()> m_luaDraw;
  const tools::ServiceNotice* m_notice = nullptr;
  std::function<std::string()> m_noticeLanguage;
  bool m_builtinScreen = true;
  bool m_ready = false;
  std::atomic<bool> m_paused{false};
  bool m_gameRunning = false;
  uint8_t m_lastBall = 0;
  uint8_t m_lastPlayer = 0;
};
