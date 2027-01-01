#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "AudioOutput.h"
#include "DmdSampler.h"

namespace vpxhost
{
class PluginBus;
}
using PluginBus = vpxhost::PluginBus;

struct SDL_Renderer;
struct SDL_Texture;
struct SDL_Window;

class MediaPluginHost
{
 public:
  struct Options
  {
    bool enablePup = false;
    // PUP's videos and sound files are heard. Off, the pack plays silent; the ROM's
    // sound and an AltSound pack are untouched.
    bool pupSound = true;
    bool enableAltSound = false;
    bool enableB2S = false;
    // Scorbit's VPX plugin (scorbit-io/vpx-scorbit-plugin), when it is in the
    // plugin folder: it hands the game's ROM, memory and DMD to the Scorbit
    // VPX Helper on the same computer, which tracks the scores. The plugin
    // itself makes no network connection.
    bool enableScorbit = false;
    bool debug = false;
    // Prints the published audio-source topology and, once a second, per-lane
    // buffered depth. The depth is the gating measurement for this whole
    // design: every plugin audio buffer is marshalled through
    // ProcessAsyncCallbacks on the main loop, and a depth that only grows means
    // that drain cannot keep up with the producers.
    bool debugAudio = false;
    // Whether PPUC declares itself the controller for this game.
    //
    // Only true for ROM-less games. When PinMAME runs as a plugin, libpinmame
    // publishes its own ControllerDef with the identical "pinmame::<rom>" game
    // id, and a second one from PPUC does not add information -- it adds a
    // coin flip. AltSound, PUP, DOF and B2S all bind with items.front() and no
    // tie-break, and AltSound derives the audio source it overrides from
    // whichever it got, so the wrong pick silently leaves the ROM audible
    // underneath the pack.
    bool provideController = true;
    const char* pluginDir = nullptr;
    const char* pupFolder = nullptr;
    const char* altSoundFolder = nullptr;
    const char* tablePath = nullptr;
    const char* prefPath = nullptr;
    const char* gameId = nullptr;
    uint64_t hardwareGen = 0;
    int backglassWidth = 1920;
    int backglassHeight = 1080;
    int backglassScreen = 0;
    // Set from translite_window: the display runs in a window on a desktop
    // rather than owning a cabinet's screen. The only thing it decides here is
    // the mouse cursor, which a desktop user still wants and a cabinet has no
    // use for.
    bool windowed = false;
    float b2sSegmentAngleDegrees = 9.0f;
    float b2sSegmentGlow = 1.4f;
    bool b2sSegmentSmoothing = true;
  };

  MediaPluginHost(AudioOutput* audioOutput, PluginBus& bus);
  ~MediaPluginHost();

  bool Initialize(const Options& options, std::string* errorMessage);
  void Shutdown();
  void SetGameInfo(const char* gameId, uint64_t hardwareGen);
  void OnGameStart();
  void OnGameEnd();
  void QueueEvent(char source, int id, int value);
  // The game was frozen or given back (a service test): the game time the
  // plugins follow (GetGameTime) stands still meanwhile, so AltSound and PUP
  // stand still with it, as with VPX's game time in VPX. Any thread.
  void SetGamePaused(bool paused);

  // A ROM-less game's lamps, solenoids and GI strings as the boards are told
  // them. With Options::provideController they are published, from game start
  // to game end, as the CTLPI state sources of PPUC's pinmame:: controller,
  // which is what a B2S backglass lights its bulbs from (RomIDType lamp,
  // solenoid, GI string; a B2SID bulb is a lamp). Any thread.
  //
  // Lamps 1-255, solenoids 1-64, GI strings 1-8 as the game config numbers
  // them (B2S numbers them alike), GI level 0-8.
  void SetLampState(int number, uint8_t state);
  void SetSolenoidState(int number, uint8_t state);
  void SetGIState(int string, uint8_t level);

  // Drawn on top of the backglass, in the same frame, by whoever set it.
  //
  // The service overlay used to open a fullscreen window of its own. On KMSDRM
  // there is no compositor and no overlapping: two windows both presenting
  // means the panel alternates between them as fast as they draw, which is
  // exactly what it looked like. One window, one present, and the overlay is
  // simply the last thing drawn into it.
  using OverlayDraw = std::function<void(SDL_Renderer*, int, int)>;
  void SetOverlayDraw(OverlayDraw draw);
  // A game whose scoreboard sits on its B2S backglass (scoreboard.yaml
  // `backglass:`): for an output of w x h, the board's rectangle. With it
  // the frame is the B2S, PUP's scene in that rectangle (the pack's CustomPos
  // counts in parts of the board there) and the overlay on top, which draws
  // the board in the same rectangle. Without it B2S takes the window and a
  // PUP pack is not shown.
  using SceneRect = std::function<bool(int w, int h, SDL_Rect* rect)>;
  void SetB2SSceneRect(SceneRect rect);
  // A video mode covers the scene (docs/VIDEO_MODES.md): the backglass is
  // not drawn under it. PUP goes on playing (and sounding) unseen.
  void SetSceneHidden(bool hidden);
  // Whether there is a backglass window to draw into at all. A machine with a
  // translite, or with no video, has none and the overlay opens its own.
  bool HasBackglass() const;
  // The window the backglass is presented in, or null. Only for asking where
  // it is: whoever else draws to the same screen has to stand aside while the
  // overlay is up, and that is decided by whether the windows overlap.
  SDL_Window* BackglassWindow() const;
  void QueueSegmentDisplay(int digit, int value);
  void QueuePlayerScore(int player, int score);
  void QueueDmdTrigger(uint16_t id);
  // A ROM-less game's DMD frame (Options::provideController), one byte per
  // dot, depth 2 or 4. Published on the bus as the game's display, as
  // libpinmame publishes a ROM's: Serum and VNI colorize it, PUP identifies
  // it, DMDUtil sends it to the real displays. Any thread.
  void PublishDmdFrame(const uint8_t* pData, int depth, int width, int height);
  // Where the display PPUC renders itself (the virtual DMD) gets that game's
  // frames: colorized when a colorizer runs. From Process().
  void SetDmdOutput(DmdSampler::Output output);
  // Asks a Serum colorizer to play a scene, on its own message.
  void TriggerSerumScene(uint16_t id);
  // One raw byte from a sound board, passed on to AltSound as it is.
  void OnSoundCommand(int boardNo, int cmd);
  // A whole sound command from a rule (ppuc.soundCommand), with the number a
  // pack is keyed by. It is split into the bytes a ROM of the game's hardware
  // generation would write -- two for WPC DCS / WPC-S / WPC95 -- so AltSound
  // reassembles exactly that number. With a ROM running, a rule's pair waits
  // while the ROM is between the two bytes of its own. Returns false, with the
  // reason, when the generation cannot express the number.
  bool SendSoundCommand(int boardNo, uint32_t cmd, std::string* error);
  void Process();

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};
