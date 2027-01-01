#include "MediaPluginHost.h"

#include "AltSoundCommand.h"
#include "DmdSourceProvider.h"

#include "PluginDir.h"
#include "vpxhost/PluginBus.h"
#ifdef PPUC_HAS_VPXHOST_MEDIA
#include "vpxhost/MediaService.h"
#endif
#include "ScriptObject.h"
#include "PausableClock.h"


#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <initializer_list>
#include <limits>
#include <map>
#include <mutex>
#include <thread>
#include <optional>
#include <utility>
#include <unordered_map>
#include <vector>

#if defined(_WIN32) || defined(_WIN64)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "SDL3/SDL.h"
#include "SDL3_image/SDL_image.h"

#include "pinmame/PinMAMEPlugin.h"
#include "plugins/ControllerPlugin.h"
#include "plugins/LoggingPlugin.h"
#include "plugins/MsgPluginManager.h"
#include "plugins/ScriptablePlugin.h"
#include "plugins/VPXPlugin.h"

namespace
{
constexpr int kDefaultBackglassWidth = 1920;
constexpr int kDefaultBackglassHeight = 1080;
constexpr float kPi = 3.14159265358979323846f;

uint8_t FloatToByte(float value);

struct SegmentPoint
{
  float x;
  float y;
};

SDL_FColor ScaleColorAlpha(SDL_FColor color, float alphaScale)
{
  color.a = std::clamp(color.a * alphaScale, 0.0f, 1.0f);
  return color;
}

SegmentPoint SkewSegmentPoint(const SDL_FRect& rect, SegmentPoint point,
                              float skew)
{
  const float centerY = rect.y + rect.h * 0.5f;
  point.x += (point.y - centerY) * skew;
  return point;
}

SDL_FColor SegmentColor(VPXSegDisplayRenderStyle style, float tintR,
                        float tintG, float tintB, float luminance,
                        float brightness, float alpha)
{
  float baseR = 1.0f;
  float baseG = 0.35f;
  float baseB = 0.12f;
  switch (style)
  {
    case VPXSegStyle_BlueVFD:
      baseR = 0.35f;
      baseG = 0.75f;
      baseB = 1.0f;
      break;
    case VPXSegStyle_GreenVFD:
    case VPXSegStyle_GreenLED:
      baseR = 0.35f;
      baseG = 1.0f;
      baseB = 0.45f;
      break;
    case VPXSegStyle_RedLED:
      baseR = 1.0f;
      baseG = 0.12f;
      baseB = 0.08f;
      break;
    case VPXSegStyle_YellowLED:
      baseR = 1.0f;
      baseG = 0.85f;
      baseB = 0.16f;
      break;
    case VPXSegStyle_Plasma:
    case VPXSegStyle_GenPlasma:
    case VPXSegStyle_GenLED:
    default:
      break;
  }

  const float intensity = std::clamp(luminance * brightness, 0.0f, 1.0f);
  return SDL_FColor{std::clamp(baseR * tintR * intensity, 0.0f, 1.0f),
                    std::clamp(baseG * tintG * intensity, 0.0f, 1.0f),
                    std::clamp(baseB * tintB * intensity, 0.0f, 1.0f),
                    std::clamp(alpha, 0.0f, 1.0f)};
}

SDL_FRect ScaleSourceRectToOutput(const VPXRenderContext2D* ctx, float srcX,
                                  float srcY, float srcW, float srcH)
{
  const float srcWidth = ctx != nullptr && ctx->srcWidth > 0.0f
                             ? ctx->srcWidth
                             : static_cast<float>(kDefaultBackglassWidth);
  const float srcHeight = ctx != nullptr && ctx->srcHeight > 0.0f
                              ? ctx->srcHeight
                              : static_cast<float>(kDefaultBackglassHeight);
  const float outWidth = ctx != nullptr && ctx->outWidth > 0.0f
                             ? ctx->outWidth
                             : srcWidth;
  const float outHeight = ctx != nullptr && ctx->outHeight > 0.0f
                              ? ctx->outHeight
                              : srcHeight;
  const float scaleX = outWidth / srcWidth;
  const float scaleY = outHeight / srcHeight;
  return SDL_FRect{srcX * scaleX, srcY * scaleY, srcW * scaleX,
                   srcH * scaleY};
}

SDL_FRect ScaleSourceRectToOutputBottomOrigin(const VPXRenderContext2D* ctx,
                                              float srcX, float srcY,
                                              float srcW, float srcH)
{
  const float srcHeight = ctx != nullptr && ctx->srcHeight > 0.0f
                              ? ctx->srcHeight
                              : static_cast<float>(kDefaultBackglassHeight);
  return ScaleSourceRectToOutput(ctx, srcX, srcHeight - srcY - srcH, srcW,
                                 srcH);
}

void DrawFilledPolygon(SDL_Renderer* renderer,
                       const std::vector<SegmentPoint>& points,
                       const SDL_FColor& color)
{
  if (points.size() < 3)
  {
    return;
  }

  std::vector<SDL_Vertex> vertices;
  vertices.reserve(points.size());
  for (const SegmentPoint& point : points)
  {
    vertices.push_back(SDL_Vertex{SDL_FPoint{point.x, point.y}, color,
                                  SDL_FPoint{0.0f, 0.0f}});
  }

  std::vector<int> indices;
  indices.reserve((points.size() - 2) * 3);
  for (int i = 1; i < static_cast<int>(points.size()) - 1; ++i)
  {
    indices.push_back(0);
    indices.push_back(i);
    indices.push_back(i + 1);
  }

  SDL_RenderGeometry(renderer, nullptr, vertices.data(),
                     static_cast<int>(vertices.size()), indices.data(),
                     static_cast<int>(indices.size()));
}

void DrawBeveledSegment(SDL_Renderer* renderer, float x1, float y1, float x2,
                        float y2, float thickness, const SDL_FColor& color,
                        const SDL_FRect& rect, float skew)
{
  const float dx = x2 - x1;
  const float dy = y2 - y1;
  const float length = std::sqrt(dx * dx + dy * dy);
  if (length <= 0.01f)
  {
    return;
  }

  const float ux = dx / length;
  const float uy = dy / length;
  const float px = -uy;
  const float py = ux;
  const float half = thickness * 0.5f;
  const float cap = std::min(thickness * 0.85f, length * 0.28f);

  std::vector<SegmentPoint> points{
      {x1, y1},
      {x1 + ux * cap + px * half, y1 + uy * cap + py * half},
      {x2 - ux * cap + px * half, y2 - uy * cap + py * half},
      {x2, y2},
      {x2 - ux * cap - px * half, y2 - uy * cap - py * half},
      {x1 + ux * cap - px * half, y1 + uy * cap - py * half}};
  for (SegmentPoint& point : points)
  {
    point = SkewSegmentPoint(rect, point, skew);
  }
  DrawFilledPolygon(renderer, points, color);
}

void DrawSegmentDot(SDL_Renderer* renderer, float cx, float cy, float radius,
                    const SDL_FColor& color, const SDL_FRect& rect, float skew)
{
  std::vector<SegmentPoint> points;
  points.reserve(12);
  for (int i = 0; i < 12; ++i)
  {
    const float angle = (static_cast<float>(i) / 12.0f) * 2.0f * kPi;
    points.push_back(SkewSegmentPoint(
        rect,
        SegmentPoint{cx + std::cos(angle) * radius,
                     cy + std::sin(angle) * radius},
        skew));
  }
  DrawFilledPolygon(renderer, points, color);
}

void DrawSegmentByIndex(SDL_Renderer* renderer, int index, const SDL_FRect& rect,
                        float thickness, const SDL_FColor& color, float skew)
{
  const float left = rect.x + rect.w * 0.12f;
  const float right = rect.x + rect.w * 0.88f;
  const float top = rect.y + rect.h * 0.10f;
  const float middle = rect.y + rect.h * 0.50f;
  const float bottom = rect.y + rect.h * 0.90f;
  const float upper = rect.y + rect.h * 0.27f;
  const float lower = rect.y + rect.h * 0.73f;
  const float center = rect.x + rect.w * 0.50f;
  const float dotSize = std::max(2.0f, thickness * 1.5f);

  switch (index)
  {
    case 0:
      DrawBeveledSegment(renderer, left, top, right, top, thickness, color,
                         rect, skew);
      break;
    case 1:
      DrawBeveledSegment(renderer, right, top, right, middle, thickness, color,
                         rect, skew);
      break;
    case 2:
      DrawBeveledSegment(renderer, right, middle, right, bottom, thickness,
                         color, rect, skew);
      break;
    case 3:
      DrawBeveledSegment(renderer, left, bottom, right, bottom, thickness,
                         color, rect, skew);
      break;
    case 4:
      DrawBeveledSegment(renderer, left, middle, left, bottom, thickness,
                         color, rect, skew);
      break;
    case 5:
      DrawBeveledSegment(renderer, left, top, left, middle, thickness, color,
                         rect, skew);
      break;
    case 6:
      DrawBeveledSegment(renderer, left, middle, right, middle, thickness,
                         color, rect, skew);
      break;
    case 7:
      DrawSegmentDot(renderer, right + dotSize * 0.9f, bottom - dotSize * 0.5f,
                     dotSize * 0.5f, color, rect, skew);
      break;
    case 8:
      DrawBeveledSegment(renderer, left, top, center, middle, thickness, color,
                         rect, skew);
      break;
    case 9:
      DrawBeveledSegment(renderer, right, top, center, middle, thickness,
                         color, rect, skew);
      break;
    case 10:
      DrawBeveledSegment(renderer, left, bottom, center, middle, thickness,
                         color, rect, skew);
      break;
    case 11:
      DrawBeveledSegment(renderer, right, bottom, center, middle, thickness,
                         color, rect, skew);
      break;
    case 12:
      DrawBeveledSegment(renderer, center, top, center, upper, thickness,
                         color, rect, skew);
      break;
    case 13:
      DrawBeveledSegment(renderer, center, lower, center, bottom, thickness,
                         color, rect, skew);
      break;
    case 14:
      DrawBeveledSegment(renderer, left, upper, center, upper, thickness,
                         color, rect, skew);
      break;
    case 15:
      DrawBeveledSegment(renderer, center, lower, right, lower, thickness,
                         color, rect, skew);
      break;
    default:
      break;
  }
}

// One machine-state change on its way to the plugins. Matches the payload
// B2SPluginEventStream expects on "B2S"/"OnStateChange:1" byte for byte, which
// is the only un-gated way into PUP's and DOF's event streams.
struct PpucPluginEvent
{
  uint8_t type;
  int32_t index;
  int32_t value;
};

struct B2SSegmentDigitMsg
{
  int digit;
  int value;
};

struct B2SPlayerScoreMsg
{
  int player;
  int score;
};

struct HostTexture
{
  std::mutex mutex;
  int width = 0;
  int height = 0;
  VPXTextureFormat format = VPXTEXFMT_sRGBA8;
  std::vector<uint8_t> pixels;
  SDL_Texture* sdlTexture = nullptr;
  SDL_Renderer* sdlRenderer = nullptr;
  int sdlTextureWidth = 0;
  int sdlTextureHeight = 0;
  VPXTextureFormat sdlTextureFormat = VPXTEXFMT_sRGBA8;
  bool dirty = false;
};

namespace
{
// The thread that draws: the only one that may touch an SDL renderer.
std::thread::id g_drawingThread;
// Textures a plugin freed on a thread of its own, for the drawing thread to
// destroy before its next frame. PUP frees a video's frames on its command
// thread when one clip replaces another; destroying the SDL texture there
// flushed and changed the renderer while the main thread drew with it, and
// the process died about twice in three scene changes.
std::mutex g_deadTexturesMutex;
std::vector<HostTexture*> g_deadTextures;

void DestroyHostTexture(HostTexture* hostTexture)
{
  if (hostTexture->sdlTexture != nullptr)
  {
    if (hostTexture->sdlRenderer != nullptr)
    {
      SDL_FlushRenderer(hostTexture->sdlRenderer);
    }
    SDL_DestroyTexture(hostTexture->sdlTexture);
    hostTexture->sdlTexture = nullptr;
    hostTexture->sdlRenderer = nullptr;
  }
  delete hostTexture;
}

void DestroyDeadTextures()
{
  std::vector<HostTexture*> dead;
  {
    std::lock_guard<std::mutex> lock(g_deadTexturesMutex);
    dead.swap(g_deadTextures);
  }
  for (HostTexture* hostTexture : dead)
  {
    DestroyHostTexture(hostTexture);
  }
}
}  // namespace

int BytesPerPixel(VPXTextureFormat format)
{
  switch (format)
  {
    case VPXTEXFMT_sRGB565:
      return 2;
    case VPXTEXFMT_BW32F:
    case VPXTEXFMT_sRGB8:
      return 3;
    case VPXTEXFMT_sRGBA8:
    case VPXTEXFMT_sBGRA8:
    default:
      return 4;
  }
}

SDL_PixelFormat SdlFormat(VPXTextureFormat format)
{
  switch (format)
  {
    case VPXTEXFMT_sRGB565:
      return SDL_PIXELFORMAT_RGB565;
    case VPXTEXFMT_sRGB8:
      return SDL_PIXELFORMAT_RGB24;
    // b,g,r,a bytes: PUP's images and the colour DMD overlays since VPX 3e50f81.
    case VPXTEXFMT_sBGRA8:
      return SDL_PIXELFORMAT_BGRA32;
    case VPXTEXFMT_BW32F:
    case VPXTEXFMT_sRGBA8:
    default:
      return SDL_PIXELFORMAT_RGBA32;
  }
}

uint8_t FloatToByte(float value)
{
  const float clamped = std::max(0.0f, std::min(1.0f, value));
  return static_cast<uint8_t>(std::lround(clamped * 255.0f));
}

int16_t ClampInt16(float value)
{
  if (value > static_cast<float>(std::numeric_limits<int16_t>::max()))
  {
    return std::numeric_limits<int16_t>::max();
  }
  if (value < static_cast<float>(std::numeric_limits<int16_t>::min()))
  {
    return std::numeric_limits<int16_t>::min();
  }
  return static_cast<int16_t>(std::lround(value));
}

void ConvertAudioUpdateToS16(const AudioUpdateMsg& msg,
                             std::vector<int16_t>* samples)
{
  samples->clear();
  if (msg.buffer == nullptr || msg.bufferSize == 0)
  {
    return;
  }

  const float volume = std::isfinite(msg.volume)
                           ? std::clamp(msg.volume, 0.0f, 1.0f)
                           : 0.0f;
  if (msg.sampleFormat == CTLPI_AUDIO_FORMAT_SAMPLE_FLOAT)
  {
    const size_t count = msg.bufferSize / sizeof(float);
    const auto* input = reinterpret_cast<const float*>(msg.buffer);
    samples->resize(count);
    for (size_t i = 0; i < count; ++i)
    {
      (*samples)[i] = ClampInt16(input[i] * volume * 32767.0f);
    }
    return;
  }

  if (msg.sampleFormat == CTLPI_AUDIO_FORMAT_SAMPLE_INT16)
  {
    const size_t count = msg.bufferSize / sizeof(int16_t);
    const auto* input = reinterpret_cast<const int16_t*>(msg.buffer);
    samples->resize(count);
    for (size_t i = 0; i < count; ++i)
    {
      (*samples)[i] = ClampInt16(static_cast<float>(input[i]) * volume);
    }
  }
}

class SDLModuleLoader final : public MsgPI::MsgModuleLoader
{
public:
  void* Link(const std::string& directory, const std::string& file) override
  {
#if defined(_WIN32) || defined(__MINGW32__)
    SetDllDirectoryA(directory.c_str());
#else
    (void)directory;
#endif
    void* module = SDL_LoadObject(file.c_str());
#if defined(_WIN32) || defined(__MINGW32__)
    SetDllDirectoryA(nullptr);
#endif
    return module;
  }

  void Unlink(void* dynamicModule) override
  {
    SDL_UnloadObject(static_cast<SDL_SharedObject*>(dynamicModule));
  }

  void* GetFunction(void* dynamicModule,
                    const std::string& functionName) override
  {
    return reinterpret_cast<void*>(
        SDL_LoadFunction(static_cast<SDL_SharedObject*>(dynamicModule),
                         functionName.c_str()));
  }
};
}  // namespace

class MediaPluginHost::Impl
{
public:
  Impl(AudioOutput* audioOutput, PluginBus& bus) : audioOutput_(audioOutput), bus_(bus) {}
  ~Impl() { Shutdown(); }

  bool Initialize(const Options& options, std::string* errorMessage);
  void Shutdown();
  void SetGameInfo(const char* gameId, uint64_t hardwareGen);
  void OnGameStart();
  void OnGameEnd();
  void QueueEvent(char source, int id, int value);
  void SetLampState(int number, uint8_t state);
  void SetSolenoidState(int number, uint8_t state);
  void SetGIState(int string, uint8_t level);
  void SetOverlayDraw(MediaPluginHost::OverlayDraw draw) { overlayDraw_ = std::move(draw); }
  void SetB2SSceneRect(MediaPluginHost::SceneRect rect) { b2sSceneRect_ = std::move(rect); }
  // PUP's scene into the board's rectangle on the B2S (SetB2SSceneRect).
  void RenderSceneOnB2S(const AncillaryRendererDef* entries, unsigned int count, const VPXRenderContext2D& ctx);
  void SetSceneHidden(bool hidden) { sceneHidden_.store(hidden, std::memory_order_release); }
  bool HasBackglass() const { return backglassRenderer_ != nullptr; }
  SDL_Window* BackglassWindow() const { return backglassRenderer_ != nullptr ? backglassWindow_ : nullptr; }
  void QueueSegmentDisplay(int digit, int value);
  void QueuePlayerScore(int player, int score);
  void QueueDmdTrigger(uint16_t id);
  void PublishDmdFrame(const uint8_t* pData, int depth, int width, int height);
  void SetDmdOutput(DmdSampler::Output output);
  void TriggerSerumScene(uint16_t id);
  void OnSoundCommand(int boardNo, int cmd);
  bool SendSoundCommand(int boardNo, uint32_t cmd, std::string* error);
  void Process();
  void SetGamePaused(bool paused) { gameClock_.SetPaused(paused); }

private:
  static void HostPluginLoad(uint32_t, const MsgPluginAPI*) {}
  static void HostPluginUnload() {}

  static void MSGPIAPI OnGetVpxApi(unsigned int, void*, void* msgData);
  static void MSGPIAPI OnGetAudioSrc(unsigned int, void*, void* msgData);
  static void MSGPIAPI OnAudioUpdate(unsigned int, void*, void* msgData);
  static void MSGPIAPI OnGetBackglassRenderer(unsigned int, void*,
                                              void* msgData);
  static void MSGPIAPI OnGetMachineState(unsigned int, void*, void* msgData);
  static void MSGPIAPI OnAudioCmdSeen(unsigned int, void*, void* msgData);

  void OnAudioSrcChanged();
  void DispatchRuleSoundCommands();



  static void MSGPIAPI GetVpxInfo(VPXInfo* info);
  static void MSGPIAPI GetTableInfo(VPXTableInfo* info);
  static unsigned int MSGPIAPI PushNotification(const char*, int) { return 0; }
  static unsigned int MSGPIAPI UpdateNotification(unsigned int, const char*,
                                                  int)
  {
    return 0;
  }
  static void MSGPIAPI DisableStaticPrerendering(int) {}
  static void MSGPIAPI GetActiveViewSetup(VPXViewSetupDef*) {}
  static void MSGPIAPI SetActiveViewSetup(VPXViewSetupDef*) {}
  static void MSGPIAPI GetInputState(VPXInputState*) {}
  static void MSGPIAPI SetInputState(VPXInputState*) {}
  static double MSGPIAPI GetGameTime();
  static VPXTexture MSGPIAPI CreateTexture(uint8_t* rawData, int size);
  static void MSGPIAPI UpdateTexture(VPXTexture* texture, int width, int height,
                                     VPXTextureFormat format,
                                     const void* image);
  static VPXTextureInfo* MSGPIAPI GetTextureInfo(VPXTexture texture);
  static void MSGPIAPI DeleteTexture(VPXTexture texture);
  static void MSGPIAPI UpdateTextureFromFrame(Media media, MediaFrame frame, VPXTexture* texture);

  static int MSGPIAPI RenderBackglass(VPXRenderContext2D* renderCtx,
                                      void* context);
  static void MSGPIAPI DrawImage(VPXRenderContext2D* ctx, VPXTexture texture,
                                 float tintR, float tintG, float tintB,
                                 float alpha, float texX, float texY,
                                 float texW, float texH, float pivotX,
                                 float pivotY, float rotation, float srcX,
                                 float srcY, float srcW, float srcH);
  static void MSGPIAPI DrawDisplay(VPXRenderContext2D*, VPXDisplayRenderStyle,
                                   VPXTexture, float, float, float, float,
                                   float, float, float, float, float, float,
                                   float, VPXTexture, float, float, float,
                                   float, float, float, float, float, float,
                                   float, float, float, float) {}
  static void MSGPIAPI DrawSegDisplay(VPXRenderContext2D*,
                                      VPXSegDisplayRenderStyle,
                                      VPXSegDisplayHint, VPXTexture, float,
                                      float, float, float, float, float, float,
                                      float, float, float, float,
                                      SegElementType,
                                      const float*, float, float, float, float,
                                      float, float, float, float, float, float,
                                      float, float, float);

  bool EnsureB2SServer();
  void ReleaseB2SServer();
  bool CallB2SMember(const char* name, std::initializer_list<const char*> argTypes,
                     ScriptVariant* args);
  void DispatchB2SEvent(const PpucPluginEvent& event);
  void PublishOutputStates();
  static void MSGPIAPI GetOutputState(void* context, void* result);
  void DispatchB2SSegmentDigit(const B2SSegmentDigitMsg& digit);
  void DispatchB2SPlayerScore(const B2SPlayerScoreMsg& score);
  bool EnsureBackglassWindow();
  void DestroyBackglassWindow();

  AudioOutput* audioOutput_ = nullptr;
  bool debugAudio_ = false;
  // PUP's, with its sound switched off; 0 mutes nobody.
  unsigned int mutedEndpoint_ = 0;
  bool IsMuted(const CtlResId& source) const { return mutedEndpoint_ != 0 && source.endpointId == mutedEndpoint_; }
  uint64_t lastAudioDebugMs_ = 0;
  PluginBus& bus_;
  std::mutex pendingMutex_;
  std::vector<PpucPluginEvent> pendingEvents_;
  std::vector<B2SSegmentDigitMsg> pendingB2SSegmentDigits_;
  std::vector<B2SPlayerScoreMsg> pendingB2SPlayerScores_;
  std::vector<std::pair<int, int>> pendingSoundCommands_;
  // Rule commands already split into the bytes the ROM would have written.
  // Queued separately from the ROM's own, because they may have to wait for a
  // ROM byte pair to complete; held_ is only touched on the main thread.
  struct RuleSoundCommand
  {
    int boardNo = 0;
    std::vector<uint32_t> bytes;
  };
  std::vector<RuleSoundCommand> pendingRuleSoundCommands_;
  std::vector<RuleSoundCommand> heldRuleSoundCommands_;
  uint64_t heldRuleSoundSinceMs_ = 0;
  // Every byte any sender put on PMPI_EVT_ON_AUDIO_CMD, the host included,
  // and when the last one came. Rule commands are whole pairs, so the parity
  // says whether a ROM is between the two bytes of a command.
  uint64_t audioCmdBytesSeen_ = 0;
  uint64_t lastAudioCmdMs_ = 0;
  std::unordered_map<int, int> debugLastB2SSegmentDigit_;
  Options options_;
  std::string pluginDir_;
  std::string pupFolder_;
  std::string altSoundFolder_;
  std::string tablePath_;
  std::string prefPath_;
  std::string gameId_;
  bool initialized_ = false;
  bool gameStarted_ = false;
  bool sdlVideoInitialized_ = false;
  SDL_Window* backglassWindow_ = nullptr;
  SDL_Renderer* backglassRenderer_ = nullptr;
  MediaPluginHost::OverlayDraw overlayDraw_;
  MediaPluginHost::SceneRect b2sSceneRect_;
  std::atomic<bool> sceneHidden_{false};
  bool backglassFrameDrewImage_ = false;
  bool loggedNoBackglassRenderer_ = false;
  bool loggedNoPluginBackglassRenderer_ = false;
  bool loggedBackglassRenderer_ = false;
  bool loggedRendererContention_ = false;
  bool loggedB2SServerUnavailable_ = false;
  uint64_t lastBackglassDiagnosticMs_ = 0;
  // Backglass frames at the display's refresh rate, at most 60 a second.
  uint64_t backglassFrameNs_ = 1000000000ull / 60;
  uint64_t nextBackglassFrameNs_ = 0;

  unsigned int getVpxApiId_ = 0;
  unsigned int getAudioSrcId_ = 0;
  unsigned int audioUpdateId_ = 0;
  unsigned int getAuxRendererId_ = 0;
  unsigned int onVpxGameStartId_ = 0;
  unsigned int onVpxGameEndId_ = 0;
  unsigned int onAudioCmdId_ = 0;
  unsigned int getMachineStateId_ = 0;
  bool answersMachineState_ = false;
  std::unique_ptr<PinballPlugin::Controller::CtrlItemProvider<ControllerDef>> controllerProvider_;
  // A ROM-less game's DMD on the bus, and the display PPUC renders from it.
  std::unique_ptr<DmdSourceProvider> dmdProvider_;
  std::unique_ptr<DmdSampler> dmdSampler_;
  DmdSampler::Output dmdOutput_;
  // A ROM-less game's outputs as CTLPI state sources (SetLampState and
  // PublishOutputStates). Written from any thread, read by B2S on its own.
  static constexpr int kStateLamps = 255;     // 1..255
  static constexpr int kStateSolenoids = 64;  // 1..64
  static constexpr int kStateGIStrings = 8;   // mapping 0..7: config strings 1..8
  struct OutputStateRef
  {
    const Impl* self;
    int group;
    int number;
  };
  std::array<std::atomic<uint8_t>, kStateLamps + 1> lampStates_{};
  std::array<std::atomic<uint8_t>, kStateSolenoids + 1> solenoidStates_{};
  std::array<std::atomic<uint8_t>, kStateGIStrings> giStates_{};
  std::vector<OutputStateRef> outputStateRefs_;
  std::vector<StateDef> outputStateDefs_;
  std::unique_ptr<PinballPlugin::Controller::CtrlItemProvider<StateSrcId>> outputStateProvider_;
#ifdef PPUC_HAS_VPXHOST_MEDIA
  // Decodes the videos of PUP (and FlexDMD): since vpinball bc03310 they ask
  // the host for a MediaAPI instead of decoding themselves.
  std::unique_ptr<vpxhost::MediaService> media_;
#endif
  std::unique_ptr<PinballPlugin::Controller::CtrlItemConsumer<AudioSrcId>> audioSources_;
  std::string controllerGameId_;
  unsigned int b2sStateChangeId_ = 0;
  unsigned int serumTriggerSceneId_ = 0;
  unsigned int onPrepareFrameId_ = 0;
  // The game time the plugins follow (GetGameTime): SDL's ticks, standing
  // still while the game is frozen (a service test). AltSound mixes and PUP
  // plays on it, so they stand still with the game, as they do with VPX's
  // game time in VPX.
  PausableClock gameClock_{[] { return static_cast<uint64_t>(SDL_GetTicks()); }};

  AudioSrcId pinmameAudioSrc_ = {};
  ScriptObject b2sServer_;

  static Impl* instance_;
  static VPXPluginAPI vpxApi_;
};

MediaPluginHost::Impl* MediaPluginHost::Impl::instance_ = nullptr;

VPXPluginAPI MediaPluginHost::Impl::vpxApi_ = {
    .GetVpxInfo = &MediaPluginHost::Impl::GetVpxInfo,
    .GetTableInfo = &MediaPluginHost::Impl::GetTableInfo,
    .PushNotification = &MediaPluginHost::Impl::PushNotification,
    .UpdateNotification = &MediaPluginHost::Impl::UpdateNotification,
    .DisableStaticPrerendering = &MediaPluginHost::Impl::DisableStaticPrerendering,
    .GetActiveViewSetup = &MediaPluginHost::Impl::GetActiveViewSetup,
    .SetActiveViewSetup = &MediaPluginHost::Impl::SetActiveViewSetup,
    .GetInputState = &MediaPluginHost::Impl::GetInputState,
    .SetInputState = &MediaPluginHost::Impl::SetInputState,
    .GetGameTime = &MediaPluginHost::Impl::GetGameTime,
    .CreateTexture = &MediaPluginHost::Impl::CreateTexture,
    .UpdateTexture = &MediaPluginHost::Impl::UpdateTexture,
    .GetTextureInfo = &MediaPluginHost::Impl::GetTextureInfo,
    .DeleteTexture = &MediaPluginHost::Impl::DeleteTexture,
    .UpdateTextureFromFrame = &MediaPluginHost::Impl::UpdateTextureFromFrame,
};

bool MediaPluginHost::Impl::Initialize(const Options& options,
                                       std::string* errorMessage)
{
  if (errorMessage != nullptr)
  {
    errorMessage->clear();
  }
  if (initialized_)
  {
    return true;
  }

  instance_ = this;
  options_ = options;
  pluginDir_ = ResolvePluginDir(options.pluginDir);
  pupFolder_ = options.pupFolder && options.pupFolder[0] != '\0'
                   ? options.pupFolder
                   : (std::getenv("HOME") ? std::getenv("HOME") : "");
  altSoundFolder_ = options.altSoundFolder && options.altSoundFolder[0] != '\0'
                        ? options.altSoundFolder
                        : "";
  tablePath_ = options.tablePath && options.tablePath[0] != '\0'
                   ? options.tablePath
                   : ".";
  prefPath_ = options.prefPath && options.prefPath[0] != '\0'
                  ? options.prefPath
                  : (std::getenv("HOME") ? std::getenv("HOME") : ".");
  debugAudio_ = options.debugAudio;
  SetGameInfo(options.gameId, options.hardwareGen);

  const MsgPluginAPI& api = bus_.Api();
  getVpxApiId_ = api.GetMsgID(VPXPI_NAMESPACE, VPXPI_MSG_GET_API);
  getAudioSrcId_ = api.GetMsgID(CTLPI_NAMESPACE, CTLPI_AUDIO_GET_SRC_MSG);
  audioUpdateId_ = api.GetMsgID(CTLPI_NAMESPACE, CTLPI_AUDIO_ON_UPDATE_MSG);
  getAuxRendererId_ = api.GetMsgID(VPXPI_NAMESPACE, VPXPI_MSG_GET_AUX_RENDERER);
  onVpxGameStartId_ = api.GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_GAME_START);
  onVpxGameEndId_ = api.GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_GAME_END);
  onAudioCmdId_ = api.GetMsgID(PMPI_NAMESPACE, PMPI_EVT_ON_AUDIO_CMD);
  api.SubscribeMsg(bus_.HostEndpointId(), onAudioCmdId_, OnAudioCmdSeen, this);

  // AltSound asks for the hardware generation before it reads a single sound
  // command: libaltsound reassembles commands from bytes by rules that differ
  // per generation. libpinmame answers when a ROM runs. For a ROM-less game
  // nobody did, the generation stayed 0, and a DCS pack heard every byte as a
  // command of its own. Answered only by the controller's owner, so a ROM's
  // own answer is never contradicted.
  if (options.provideController)
  {
    getMachineStateId_ = api.GetMsgID(PMPI_NAMESPACE, PMPI_GET_MACHINE_STATE);
    api.SubscribeMsg(bus_.HostEndpointId(), getMachineStateId_, OnGetMachineState, this);
    answersMachineState_ = true;
  }

  if (options.provideController)
  {
    controllerProvider_ = std::make_unique<
        PinballPlugin::Controller::CtrlItemProvider<ControllerDef>>(
        &api, bus_.HostEndpointId(), CTLPI_CONTROLLERS_GET_MSG,
        CTLPI_CONTROLLERS_ON_CHG_MSG);
    outputStateProvider_ = std::make_unique<PinballPlugin::Controller::CtrlItemProvider<StateSrcId>>(
        &api, bus_.HostEndpointId(), CTLPI_STATE_GET_SRC_MSG, CTLPI_STATE_ON_SRC_CHG_MSG);
    dmdProvider_ = std::make_unique<DmdSourceProvider>(api, bus_.HostEndpointId());
    dmdSampler_ = std::make_unique<DmdSampler>(api, bus_.HostEndpointId(), options.debug);
  }
  // PUPPI_MSG_QUEUE_EVENT was a PPUC-only addition to the fork and no longer
  // exists: PUP discovers controller state from the bus instead of being
  // pushed events. B2SPluginEventStream -- which drives both PUP and DOF --
  // still subscribes unconditionally to this message, so it stays the way to
  // inject the state no controller can know: rules-authored triggers, and the
  // board-local switches PinMAME never sees.
  b2sStateChangeId_ = api.GetMsgID("B2S", "OnStateChange:1");
  // Serum's scene generator is reached through its own message. It used to be
  // told via a 'D' event on the B2S message above, which happened to work only
  // because PPUC is what publishes those -- nothing in vpinball does, so the
  // colorizer heard nothing in any other host.
  serumTriggerSceneId_ = api.GetMsgID("Serum", "TriggerScene:1");
  onPrepareFrameId_ = api.GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_PREPARE_FRAME);

  // Overriding is declared source to source, so the host has to see the whole
  // published topology to know which lanes AltSound (or anything else) is
  // claiming. Nothing pushes that; it has to be consumed.
  audioSources_ = std::make_unique<PinballPlugin::Controller::CtrlItemConsumer<AudioSrcId>>(
      &api, bus_.HostEndpointId(), CTLPI_AUDIO_GET_SRC_MSG, CTLPI_AUDIO_ON_SRC_CHG_MSG,
      [](std::vector<AudioSrcId>&) {}, []() {}, [this]() { OnAudioSrcChanged(); });
  audioSources_->Subscribe();

  api.SubscribeMsg(bus_.HostEndpointId(), getVpxApiId_, OnGetVpxApi, this);
  api.SubscribeMsg(bus_.HostEndpointId(), getAudioSrcId_, OnGetAudioSrc, this);
  api.SubscribeMsg(bus_.HostEndpointId(), audioUpdateId_, OnAudioUpdate, this);
  api.SubscribeMsg(bus_.HostEndpointId(), getAuxRendererId_, OnGetBackglassRenderer,
                   this);
#ifdef PPUC_HAS_VPXHOST_MEDIA
  // Before PUP loads: it asks for the MediaAPI once, when it loads.
  media_ = std::make_unique<vpxhost::MediaService>(
      bus_, [](unsigned int, const std::string& message) { std::printf("Media: %s\n", message.c_str()); });
#endif

  if (options.enablePup)
  {
    // The plugin reads PUPFolder at load and expects <PUPFolder>/pupvideos.
    // Without it, it falls back to a per-table pupvideos folder that PPUC's
    // layout does not have, logs "No global PUP folder configured", and plays
    // nothing -- while libdmdutil, which gets the same path directly, happily
    // loads the pack's DMD triggers. Half the pack working is worse than none.
    if (!pupFolder_.empty())
    {
      bus_.SetSettingOverride("PUP", "PUPFolder", pupFolder_);
    }
    bus_.LoadPluginById("PUP");
    if (!options.pupSound)
    {
      mutedEndpoint_ = api.GetPluginEndpoint("PUP");
      printf("PUP: the pack's sound is off ([Runtime] PUPSound)\n");
    }
  }
  if (options.enableAltSound)
  {
    // The plugin reads Folder at load, takes its parent, and looks for
    // <parent>/altsound/<rom>. So the value has to be the directory holding the
    // per-ROM folders, not a ROM's own folder -- passing the latter would send
    // it looking in .../altsound/altsound/<rom>.
    //
    // PPUC's own default is the ROM folder, pinmame/altsound/<rom>, so
    // normalise here rather than making the caller know.
    if (!altSoundFolder_.empty())
    {
      std::filesystem::path folder(altSoundFolder_);
      if (!gameId_.empty() && folder.filename() == gameId_)
      {
        folder = folder.parent_path();
      }
      bus_.SetSettingOverride("AltSound", "Folder", folder.string());
    }
    bus_.LoadPluginById("AltSound");
  }
  if (options.enableB2S)
  {
    bus_.LoadPluginById("B2S");
    EnsureB2SServer();
  }
  if (options.enableScorbit && !bus_.LoadPluginById("Scorbit"))
  {
    std::printf("Scorbit: the Scorbit plugin is not in %s\n", options.pluginDir ? options.pluginDir : "the plugin folder");
  }

  pinmameAudioSrc_.id.endpointId = bus_.HostEndpointId();
  // resId 0 by convention: an overrider names its target as {endpointId, 0},
  // which is what AltSound publishes and what libpinmame uses for the ROM
  // stream. Numbering from 1 here would make PPUC's own audio unoverridable.
  pinmameAudioSrc_.id.resId = 0;
  pinmameAudioSrc_.overrideId.id = 0;
  pinmameAudioSrc_.name = "PPUC";
  pinmameAudioSrc_.desc = "PPUC game audio";
  pinmameAudioSrc_.target = CTLPI_AUDIO_TARGET_BACKGLASS;

  // The thread that initializes is the one that draws (the main loop).
  g_drawingThread = std::this_thread::get_id();
  initialized_ = true;
  return true;
}

void MediaPluginHost::Impl::Shutdown()
{
  if (!initialized_ && instance_ != this)
  {
    return;
  }

  OnGameEnd();
  ReleaseB2SServer();
  // While the renderer they belong to still exists.
  DestroyDeadTextures();
  DestroyBackglassWindow();

  // PluginBus unloads the plugins and clears the script registries; it
  // outlives this object precisely so that happens after every client is gone.
  const MsgPluginAPI& api = bus_.Api();

  if (getVpxApiId_ != 0)
  {
    api.UnsubscribeMsg(getVpxApiId_, OnGetVpxApi, this);
    api.ReleaseMsgID(getVpxApiId_);
    getVpxApiId_ = 0;
  }
#ifdef PPUC_HAS_VPXHOST_MEDIA
  // Only stops the answers: PUP closes its sessions when the bus unloads it,
  // later, through the MediaAPI table it got at load, which stays valid.
  media_.reset();
#endif
  if (getAudioSrcId_ != 0)
  {
    api.UnsubscribeMsg(getAudioSrcId_, OnGetAudioSrc, this);
    api.ReleaseMsgID(getAudioSrcId_);
    getAudioSrcId_ = 0;
  }
  if (audioUpdateId_ != 0)
  {
    api.UnsubscribeMsg(audioUpdateId_, OnAudioUpdate, this);
    api.ReleaseMsgID(audioUpdateId_);
    audioUpdateId_ = 0;
  }
  if (getAuxRendererId_ != 0)
  {
    api.UnsubscribeMsg(getAuxRendererId_, OnGetBackglassRenderer, this);
    api.ReleaseMsgID(getAuxRendererId_);
    getAuxRendererId_ = 0;
  }
  // Mandatory: CtrlItemConsumer's destructor asserts it is not still subscribed.
  if (audioSources_)
  {
    audioSources_->Unsubscribe();
    audioSources_.reset();
  }
  // The providers must go before the endpoint that owns them.
  dmdSampler_.reset();
  dmdProvider_.reset();
  outputStateProvider_.reset();
  controllerProvider_.reset();
  if (serumTriggerSceneId_ != 0)
  {
    api.ReleaseMsgID(serumTriggerSceneId_);
    serumTriggerSceneId_ = 0;
  }
  if (onPrepareFrameId_ != 0)
  {
    api.ReleaseMsgID(onPrepareFrameId_);
    onPrepareFrameId_ = 0;
  }
  if (onAudioCmdId_ != 0)
  {
    api.UnsubscribeMsg(onAudioCmdId_, OnAudioCmdSeen, this);
    api.ReleaseMsgID(onAudioCmdId_);
    onAudioCmdId_ = 0;
  }
  if (getMachineStateId_ != 0)
  {
    if (answersMachineState_)
    {
      api.UnsubscribeMsg(getMachineStateId_, OnGetMachineState, this);
      answersMachineState_ = false;
    }
    api.ReleaseMsgID(getMachineStateId_);
    getMachineStateId_ = 0;
  }
  heldRuleSoundCommands_.clear();
  if (onVpxGameStartId_ != 0)
  {
    api.ReleaseMsgID(onVpxGameStartId_);
    onVpxGameStartId_ = 0;
  }
  if (onVpxGameEndId_ != 0)
  {
    api.ReleaseMsgID(onVpxGameEndId_);
    onVpxGameEndId_ = 0;
  }
  if (b2sStateChangeId_ != 0)
  {
    api.ReleaseMsgID(b2sStateChangeId_);
    b2sStateChangeId_ = 0;
  }

  initialized_ = false;
  if (instance_ == this)
  {
    instance_ = nullptr;
  }
}

void MediaPluginHost::Impl::SetGameInfo(const char* gameId,
                                        uint64_t hardwareGen)
{
  gameId_ = gameId && gameId[0] != '\0' ? gameId : "";
  options_.hardwareGen = hardwareGen;
}

void MediaPluginHost::Impl::OnGameStart()
{
  if (!initialized_ || gameStarted_ || gameId_.empty())
  {
    return;
  }
  gameStarted_ = true;
  // As VPX does when a table starts: the plugins that follow a game rather
  // than a controller (Scorbit, DOF) start their session here. OnGameEnd is
  // its counterpart.
  bus_.Api().BroadcastMsg(bus_.HostEndpointId(), onVpxGameStartId_, nullptr);

  // A controller appearing IS the game-start signal now; there is no start
  // event any more. AltSound, PUP, B2S, DOF and Serum all bind by consuming
  // CTLPI_CONTROLLERS_GET_MSG and filtering on the gameId prefix.
  //
  // For a ROM-less game nothing else publishes one, so this is what makes them
  // activate at all. When PinMAME runs as a plugin libpinmame publishes its own
  // and PPUC stays out of the way rather than making the list ambiguous -- see
  // Options::provideController.
  //
  // The prefix is "pinmame::" rather than something PPUC-specific because
  // gameId names *what is emulated and how it is exposed*, not who is
  // emulating it (ControllerPlugin.h). PPUC runs the same ROMs and its
  // AltSound/PUP/B2S assets are keyed by the same names, so this is accurate.
  controllerGameId_ = std::string(PMPI_GAMEID_PREFIX) + gameId_;
  if (!controllerProvider_)
  {
    return;
  }
  controllerProvider_->SetItem({
      .endpointId = bus_.HostEndpointId(),
      .gameId = controllerGameId_.c_str(),
  });
  PublishOutputStates();
}

void MediaPluginHost::Impl::OnGameEnd()
{
  if (!initialized_ || !gameStarted_)
  {
    return;
  }
  // Withdrawing the controller is the game-end signal.
  if (outputStateProvider_)
  {
    outputStateProvider_->ClearItems();
  }
  if (controllerProvider_)
  {
    controllerProvider_->ClearItems();
  }
  controllerGameId_.clear();
  bus_.Api().BroadcastMsg(bus_.HostEndpointId(), onVpxGameEndId_, nullptr);
  gameStarted_ = false;
}

void MediaPluginHost::Impl::QueueEvent(char source, int id, int value)
{
  if (!initialized_)
  {
    return;
  }
  std::lock_guard<std::mutex> lock(pendingMutex_);
  if (pendingEvents_.size() < 1024)
  {
    pendingEvents_.push_back(PpucPluginEvent{static_cast<uint8_t>(source), id, value});
  }
}

void MediaPluginHost::Impl::SetLampState(int number, uint8_t state)
{
  if (number >= 1 && number <= kStateLamps)
  {
    lampStates_[number].store(state != 0 ? 1 : 0, std::memory_order_relaxed);
  }
}

void MediaPluginHost::Impl::SetSolenoidState(int number, uint8_t state)
{
  if (number >= 1 && number <= kStateSolenoids)
  {
    solenoidStates_[number].store(state != 0 ? 1 : 0, std::memory_order_relaxed);
  }
}

void MediaPluginHost::Impl::SetGIState(int string, uint8_t level)
{
  if (string >= 1 && string <= kStateGIStrings)
  {
    giStates_[string - 1].store(std::min<uint8_t>(level, 8), std::memory_order_relaxed);
  }
}

// What B2S reads for a bulb bound to a lamp, a solenoid or a GI string, as
// libpinmame and the VPX plugin (PpucPlugin.cpp, "B2S backglass") give it:
// a float relative brightness, GI as its level / 8. B2S calls it every frame
// it draws, from its own thread.
void MSGPIAPI MediaPluginHost::Impl::GetOutputState(void* context, void* result)
{
  const auto* ref = static_cast<const OutputStateRef*>(context);
  float value = 0.f;
  switch (ref->group)
  {
    case PMPI_GROUP_LAMP:
      value = ref->self->lampStates_[ref->number].load(std::memory_order_relaxed) != 0 ? 1.f : 0.f;
      break;
    case PMPI_GROUP_SOLENOID:
      value = ref->self->solenoidStates_[ref->number].load(std::memory_order_relaxed) != 0 ? 1.f : 0.f;
      break;
    case PMPI_GROUP_GI:
      value = static_cast<float>(ref->self->giStates_[ref->number].load(std::memory_order_relaxed)) / 8.f;
      break;
    default:
      break;
  }
  *static_cast<float*>(result) = value;
}

// A B2S binds a light through the state sources of the controller that names
// the ROM -- for a ROM-less game PPUC's (OnGameStart). Without them every bulb
// with a RomID stayed dark, and B2SSetData alone could not make up for it:
// lamps, solenoids and GI all landed on one id space, B2S's lamp channel.
void MediaPluginHost::Impl::PublishOutputStates()
{
  if (!outputStateProvider_)
  {
    return;
  }
  if (outputStateDefs_.empty())
  {
    // Built once: the defs point into the refs, which never move after this.
    outputStateRefs_.reserve(kStateLamps + kStateSolenoids + kStateGIStrings);
    for (int n = 1; n <= kStateLamps; ++n) outputStateRefs_.push_back({this, PMPI_GROUP_LAMP, n});
    for (int n = 1; n <= kStateSolenoids; ++n) outputStateRefs_.push_back({this, PMPI_GROUP_SOLENOID, n});
    for (int n = 0; n < kStateGIStrings; ++n) outputStateRefs_.push_back({this, PMPI_GROUP_GI, n});
    outputStateDefs_.reserve(outputStateRefs_.size());
    for (OutputStateRef& ref : outputStateRefs_)
    {
      StateDef def{};
      def.mappingId = static_cast<uint32_t>(ref.number);
      def.dataFormat = CTLPI_STATE_FORMAT_FLOAT;
      def.semanticType = CTLPI_STATE_TYPE_RELATIVE_BRIGHTNESS;
      def.callContext = &ref;
      def.GetState = GetOutputState;
      outputStateDefs_.push_back(def);
    }
  }
  const uint32_t endpointId = bus_.HostEndpointId();
  const auto source = [endpointId](int group, const char* name, const char* desc, int count, StateDef* defs)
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
  StateDef* defs = outputStateDefs_.data();
  outputStateProvider_->ClearItems();
  outputStateProvider_->AddItems({
      source(PMPI_GROUP_LAMP, "Lamps", "The PPUC game's lamps", kStateLamps, defs),
      source(PMPI_GROUP_SOLENOID, "Solenoids", "The PPUC game's solenoids", kStateSolenoids, defs + kStateLamps),
      source(PMPI_GROUP_GI, "Global Illumination", "The PPUC game's GI strings", kStateGIStrings,
             defs + kStateLamps + kStateSolenoids),
  });
}

void MediaPluginHost::Impl::QueueSegmentDisplay(int digit, int value)
{
  if (!initialized_ || !options_.enableB2S)
  {
    return;
  }
  std::lock_guard<std::mutex> lock(pendingMutex_);
  if (pendingB2SSegmentDigits_.size() < 1024)
  {
    pendingB2SSegmentDigits_.push_back(B2SSegmentDigitMsg{digit, value});
  }
}

void MediaPluginHost::Impl::QueuePlayerScore(int player, int score)
{
  if (!initialized_ || !options_.enableB2S)
  {
    return;
  }
  std::lock_guard<std::mutex> lock(pendingMutex_);
  if (pendingB2SPlayerScores_.size() < 128)
  {
    pendingB2SPlayerScores_.push_back(B2SPlayerScoreMsg{player, score});
  }
}

void MediaPluginHost::Impl::PublishDmdFrame(const uint8_t* pData, int depth, int width, int height)
{
  if (dmdProvider_) dmdProvider_->Publish(pData, width, height, depth);
}

void MediaPluginHost::Impl::SetDmdOutput(DmdSampler::Output output) { dmdOutput_ = std::move(output); }

void MediaPluginHost::Impl::QueueDmdTrigger(uint16_t id)
{
  QueueEvent('D', id, 1);
  QueueEvent('D', id, 0);
}

void MediaPluginHost::Impl::TriggerSerumScene(uint16_t id)
{
  if (!initialized_ || serumTriggerSceneId_ == 0)
  {
    return;
  }
  unsigned int scene = id;
  bus_.Api().BroadcastMsg(bus_.HostEndpointId(), serumTriggerSceneId_, &scene);
}

void MediaPluginHost::Impl::OnSoundCommand(int boardNo, int cmd)
{
  if (!initialized_ || onAudioCmdId_ == 0)
  {
    return;
  }
  std::lock_guard<std::mutex> lock(pendingMutex_);
  if (pendingSoundCommands_.size() < 1024)
  {
    pendingSoundCommands_.push_back({boardNo, cmd});
  }
}

bool MediaPluginHost::Impl::SendSoundCommand(int boardNo, uint32_t cmd, std::string* error)
{
  if (!initialized_ || onAudioCmdId_ == 0)
  {
    if (error != nullptr)
    {
      *error = "no plugin host";
    }
    return false;
  }
  RuleSoundCommand command;
  command.boardNo = boardNo;
  if (!AltSoundCommand::Encode(options_.hardwareGen, cmd, &command.bytes, error))
  {
    return false;
  }
  std::lock_guard<std::mutex> lock(pendingMutex_);
  if (pendingRuleSoundCommands_.size() >= 1024)
  {
    if (error != nullptr)
    {
      *error = "sound command queue full";
    }
    return false;
  }
  pendingRuleSoundCommands_.push_back(std::move(command));
  return true;
}

// The ROM's bytes come off the emulation thread through RunOnMainThread, one
// callback each, so a ROM pair can straddle two bus drains -- and this runs in
// between. Sending a rule's pair there would make libaltsound pair the ROM's
// high byte with the rule's, and the rule's low byte with the ROM's: two wrong
// samples instead of two right ones. So while the byte count is odd the rule
// commands wait. The DCS board itself drops a half-received command after
// 100 ms, which bounds the wait: a ROM that really left a byte dangling does
// not hold rule sounds back for good.
void MediaPluginHost::Impl::DispatchRuleSoundCommands()
{
  if (heldRuleSoundCommands_.empty())
  {
    return;
  }
  const uint64_t nowMs = SDL_GetTicks();
  if (AltSoundCommand::SendsBytePairs(options_.hardwareGen) && (audioCmdBytesSeen_ & 1) != 0)
  {
    if (heldRuleSoundSinceMs_ == 0)
    {
      heldRuleSoundSinceMs_ = nowMs;
    }
    if (nowMs - heldRuleSoundSinceMs_ < 100 && nowMs - lastAudioCmdMs_ < 100)
    {
      return;
    }
    // Realign: whatever libaltsound does with the dangling byte, the rule's
    // pairs are counted from here.
    ++audioCmdBytesSeen_;
  }
  heldRuleSoundSinceMs_ = 0;
  std::vector<RuleSoundCommand> commands;
  commands.swap(heldRuleSoundCommands_);
  for (const RuleSoundCommand& command : commands)
  {
    for (const uint32_t byte : command.bytes)
    {
      PinMAMEChildBoardEventMsg msg{
          .boardNo = static_cast<uint32_t>(command.boardNo),
          .cmd = byte,
      };
      bus_.Api().BroadcastMsg(bus_.HostEndpointId(), onAudioCmdId_, &msg);
    }
  }
}

void MediaPluginHost::Impl::OnGetMachineState(unsigned int, void* userData, void* msgData)
{
  auto* self = static_cast<Impl*>(userData);
  auto* msg = static_cast<PinMAMEMachineStateMsg*>(msgData);
  if (self == nullptr || msg == nullptr || self->gameId_.empty())
  {
    return;
  }
  msg->version = 1;
  msg->game = self->gameId_.c_str();
  msg->rom = self->gameId_.c_str();
  msg->hardwareGen = self->options_.hardwareGen;
}

void MediaPluginHost::Impl::OnAudioCmdSeen(unsigned int, void* userData, void*)
{
  auto* self = static_cast<Impl*>(userData);
  if (self == nullptr)
  {
    return;
  }
  ++self->audioCmdBytesSeen_;
  self->lastAudioCmdMs_ = SDL_GetTicks();
}

void MediaPluginHost::Impl::Process()
{
  if (!initialized_)
  {
    return;
  }
  // A new frame, as VPX announces it: AltSound mixes up to the game time
  // here (on the thread the bus belongs to).
  if (onPrepareFrameId_ != 0)
  {
    bus_.Api().BroadcastMsg(bus_.HostEndpointId(), onPrepareFrameId_, nullptr);
  }
  // A ROM-less game's DMD: advertised with its first frame, and sampled on
  // every pass for the virtual DMD, as PluginEngine samples a ROM's.
  if (dmdProvider_) dmdProvider_->Advertise();
  if (dmdSampler_) dmdSampler_->Sample(dmdOutput_);
  // Before anything draws this frame.
  DestroyDeadTextures();
  if (debugAudio_ && audioOutput_ != nullptr)
  {
    const uint64_t nowMs = SDL_GetTicks();
    if (nowMs - lastAudioDebugMs_ >= 1000)
    {
      lastAudioDebugMs_ = nowMs;
      const std::string lanes = audioOutput_->DescribeLanes();
      if (!lanes.empty())
      {
        printf("Audio lanes:\n%s", lanes.c_str());
      }
    }
  }

  std::vector<PpucPluginEvent> events;
  std::vector<B2SSegmentDigitMsg> b2sSegmentDigits;
  std::vector<B2SPlayerScoreMsg> b2sPlayerScores;
  std::vector<std::pair<int, int>> soundCommands;
  {
    std::lock_guard<std::mutex> lock(pendingMutex_);
    heldRuleSoundCommands_.insert(heldRuleSoundCommands_.end(),
                                  std::make_move_iterator(pendingRuleSoundCommands_.begin()),
                                  std::make_move_iterator(pendingRuleSoundCommands_.end()));
    pendingRuleSoundCommands_.clear();
    events.swap(pendingEvents_);
    b2sSegmentDigits.swap(pendingB2SSegmentDigits_);
    b2sPlayerScores.swap(pendingB2SPlayerScores_);
    soundCommands.swap(pendingSoundCommands_);
  }
  for (PpucPluginEvent& event : events)
  {
    if (b2sStateChangeId_ != 0)
    {
      bus_.Api().BroadcastMsg(bus_.HostEndpointId(), b2sStateChangeId_, &event);
    }
    DispatchB2SEvent(event);
  }
  for (const B2SSegmentDigitMsg& digit : b2sSegmentDigits)
  {
    DispatchB2SSegmentDigit(digit);
  }
  for (const B2SPlayerScoreMsg& score : b2sPlayerScores)
  {
    DispatchB2SPlayerScore(score);
  }
  for (const auto& [boardNo, cmd] : soundCommands)
  {
    // CTLPI_EVT_ON_SOUND_COMMAND is gone; sound commands are a PinMAME-level
    // event now, and that is what AltSound subscribes to.
    PinMAMEChildBoardEventMsg msg{
        .boardNo = static_cast<uint32_t>(boardNo),
        .cmd = static_cast<uint32_t>(cmd),
    };
    bus_.Api().BroadcastMsg(bus_.HostEndpointId(), onAudioCmdId_, &msg);
  }
  DispatchRuleSoundCommands();
  // PluginBus::Process() drains async callbacks once per main-loop tick.

  if (!options_.enablePup && !options_.enableB2S)
  {
    return;
  }
  if (!EnsureBackglassWindow())
  {
    return;
  }
  // The main loop comes round every few microseconds, and the renderer has
  // no vsync to hold it: drawn on every pass, the backglass (PUP's videos and
  // the scoreboard over them) was drawn and presented hundreds of times a
  // second for videos that change thirty times, one CPU core flat out.
  // Everything above still runs on every pass; only the drawing waits.
  const uint64_t nowNs = SDL_GetTicksNS();
  if (nowNs < nextBackglassFrameNs_)
  {
    return;
  }
  nextBackglassFrameNs_ += backglassFrameNs_;
  if (nextBackglassFrameNs_ <= nowNs)
  {
    nextBackglassFrameNs_ = nowNs + backglassFrameNs_;  // late: no catching up
  }

  AncillaryRendererDef entries[8] = {};
  GetAncillaryRendererMsg getRenderer{
      .window = VPXWINDOW_Backglass,
      .maxEntryCount = 8,
      .count = 0,
      .entries = entries,
  };
  bus_.Api().BroadcastMsg(bus_.HostEndpointId(), getAuxRendererId_,
                                          &getRenderer);
  if (getRenderer.count == 0)
  {
    if (!loggedNoBackglassRenderer_)
    {
      std::printf("Media backglass: no ancillary renderers registered\n");
      loggedNoBackglassRenderer_ = true;
    }
    return;
  }

  AncillaryRendererDef* renderer = nullptr;
  // The backglass takes one renderer, and B2S wins when both are on. That may
  // well be the wrong call for a game that ships a PUP pack -- a pack usually
  // provides the whole backglass -- but silently picking one was the real
  // problem: a pack loads, decodes, produces audio, and never appears, with
  // nothing to say why.
  if (options_.enableB2S && options_.enablePup && !b2sSceneRect_ && !loggedRendererContention_)
  {
    loggedRendererContention_ = true;
    std::printf(
        "Media backglass: B2S and PUP are both enabled; B2S renders the backglass "
        "and the PUP pack's video will not be shown. Disable one of them.\n");
  }
  const char* preferredRendererId = options_.enableB2S ? "B2S" : nullptr;
  if (preferredRendererId != nullptr)
  {
    for (unsigned int i = 0;
         i < getRenderer.count && i < getRenderer.maxEntryCount; ++i)
    {
      if (entries[i].Render != nullptr && entries[i].id != nullptr &&
          std::strcmp(entries[i].id, preferredRendererId) == 0)
      {
        renderer = &entries[i];
        break;
      }
    }
  }
  for (unsigned int i = 0; i < getRenderer.count && i < getRenderer.maxEntryCount;
       ++i)
  {
    if (renderer != nullptr)
    {
      break;
    }
    if (entries[i].Render != nullptr &&
        (entries[i].id == nullptr ||
         std::strcmp(entries[i].id, "PPUCBackglass") != 0))
    {
      renderer = &entries[i];
      break;
    }
  }
  if (renderer == nullptr)
  {
    if (!loggedNoPluginBackglassRenderer_)
    {
      std::printf("Media backglass: no plugin renderer found among %u renderers\n",
                  getRenderer.count);
      loggedNoPluginBackglassRenderer_ = true;
    }
    return;
  }
  if (!loggedBackglassRenderer_)
  {
    std::printf("Media backglass: using renderer %s (%s)\n",
                renderer->id ? renderer->id : "<unnamed>",
                renderer->name ? renderer->name : "");
    loggedBackglassRenderer_ = true;
  }

  SDL_SetRenderDrawColor(backglassRenderer_, 0, 0, 0, 255);
  SDL_RenderClear(backglassRenderer_);

  VPXRenderContext2D ctx{
      .window = VPXWINDOW_Backglass,
      .srcWidth = static_cast<float>(options_.backglassWidth > 0
                                         ? options_.backglassWidth
                                         : kDefaultBackglassWidth),
      .srcHeight = static_cast<float>(options_.backglassHeight > 0
                                          ? options_.backglassHeight
                                          : kDefaultBackglassHeight),
      .is2D = 1,
      .outWidth = static_cast<float>(options_.backglassWidth > 0
                                         ? options_.backglassWidth
                                         : kDefaultBackglassWidth),
      .outHeight = static_cast<float>(options_.backglassHeight > 0
                                          ? options_.backglassHeight
                                          : kDefaultBackglassHeight),
      .DrawImage = &DrawImage,
      .DrawDisplay = &DrawDisplay,
      .DrawSegDisplay = &DrawSegDisplay,
      .rendererData = this,
  };

  backglassFrameDrewImage_ = false;
  const bool sceneOnB2S =
      b2sSceneRect_ && options_.enableB2S && renderer->id != nullptr && std::strcmp(renderer->id, "B2S") == 0;
  if (sceneHidden_.load(std::memory_order_acquire) && !sceneOnB2S)
  {
    // A video mode covers the window; the overlay draws everything.
    SDL_SetRenderDrawColor(backglassRenderer_, 0, 0, 0, 255);
    SDL_RenderClear(backglassRenderer_);
    int w = 0;
    int h = 0;
    if (overlayDraw_ && SDL_GetCurrentRenderOutputSize(backglassRenderer_, &w, &h) && w > 0 && h > 0)
    {
      overlayDraw_(backglassRenderer_, w, h);
    }
    SDL_RenderPresent(backglassRenderer_);
    return;
  }
  const int rendered = renderer->Render(&ctx, renderer->context);
  if (sceneOnB2S && options_.enablePup && !sceneHidden_.load(std::memory_order_acquire))
  {
    RenderSceneOnB2S(entries, std::min(getRenderer.count, getRenderer.maxEntryCount), ctx);
  }
  const uint64_t nowMs = SDL_GetTicks();
  if ((!rendered || !backglassFrameDrewImage_) &&
      nowMs - lastBackglassDiagnosticMs_ >= 2000)
  {
    std::printf("Media backglass: renderer=%s rendered=%d drewImage=%d\n",
                renderer->id ? renderer->id : "<unnamed>", rendered,
                backglassFrameDrewImage_ ? 1 : 0);
    lastBackglassDiagnosticMs_ = nowMs;
  }
  // Last, so it is on top, and inside this frame so the panel is presented
  // once. An overlay with a window of its own fought this one for the screen.
  if (overlayDraw_)
  {
    int w = 0;
    int h = 0;
    if (SDL_GetCurrentRenderOutputSize(backglassRenderer_, &w, &h) && w > 0 && h > 0)
    {
      overlayDraw_(backglassRenderer_, w, h);
    }
  }

  SDL_RenderPresent(backglassRenderer_);
}

void MediaPluginHost::Impl::RenderSceneOnB2S(const AncillaryRendererDef* entries, unsigned int count,
                                             const VPXRenderContext2D& ctx)
{
  const AncillaryRendererDef* pup = nullptr;
  for (unsigned int i = 0; i < count; ++i)
  {
    if (entries[i].Render != nullptr && entries[i].id != nullptr && std::strcmp(entries[i].id, "PUP") == 0)
    {
      pup = &entries[i];
      break;
    }
  }
  int w = 0;
  int h = 0;
  SDL_Rect rect{};
  if (pup == nullptr || !SDL_GetCurrentRenderOutputSize(backglassRenderer_, &w, &h) || w <= 0 || h <= 0 ||
      !b2sSceneRect_(w, h, &rect) || rect.w <= 0 || rect.h <= 0)
  {
    return;
  }
  // PUP draws into a backglass of the board's size; the viewport puts it
  // where the board is.
  VPXRenderContext2D scene = ctx;
  scene.srcWidth = scene.outWidth = static_cast<float>(rect.w);
  scene.srcHeight = scene.outHeight = static_cast<float>(rect.h);
  SDL_SetRenderViewport(backglassRenderer_, &rect);
  pup->Render(&scene, pup->context);
  SDL_SetRenderViewport(backglassRenderer_, nullptr);
}

void MediaPluginHost::Impl::OnGetVpxApi(unsigned int, void*, void* msgData)
{
  if (msgData != nullptr)
  {
    *static_cast<VPXPluginAPI**>(msgData) = &vpxApi_;
  }
}

void MediaPluginHost::Impl::OnGetAudioSrc(unsigned int, void* userData,
                                          void* msgData)
{
  auto* self = static_cast<Impl*>(userData);
  auto* msg = static_cast<GetAudioSrcMsg*>(msgData);
  if (self == nullptr || msg == nullptr)
  {
    return;
  }

  if (msg->count < msg->maxEntryCount && msg->entries != nullptr)
  {
    msg->entries[msg->count] = self->pinmameAudioSrc_;
  }
  msg->count++;
}

void MediaPluginHost::Impl::OnAudioUpdate(unsigned int, void* userData,
                                          void* msgData)
{
  auto* self = static_cast<Impl*>(userData);
  auto* msg = static_cast<AudioUpdateMsg*>(msgData);
  if (self == nullptr || msg == nullptr || self->audioOutput_ == nullptr ||
      msg->sourceId.endpointId == self->bus_.HostEndpointId() || self->IsMuted(msg->sourceId))
  {
    return;
  }

  if (msg->buffer == nullptr || msg->bufferSize == 0)
  {
    self->audioOutput_->StopPluginStream(msg->streamId.id);
    return;
  }

  std::vector<int16_t> samples;
  ConvertAudioUpdateToS16(*msg, &samples);
  if (samples.empty())
  {
    return;
  }

  // A source may carry several streams -- PUP runs one per media player -- so
  // the mixer is keyed on streamId. The sourceId rides along because overriding
  // is declared between sources, not streams.
  const int channels =
      msg->channelFormat == CTLPI_AUDIO_FORMAT_CHANNEL_MONO ? 1 : 2;
  self->audioOutput_->QueuePluginSamples(
      msg->sourceId.id, msg->streamId.id, samples.data(), samples.size(),
      static_cast<int>(msg->sampleRate), channels);
}

void MediaPluginHost::Impl::OnAudioSrcChanged()
{
  if (audioOutput_ == nullptr || !audioSources_)
  {
    return;
  }

  std::vector<AudioLanes::Source> lanes = audioSources_->With(
      [this](const std::vector<AudioSrcId>& items)
      {
        std::vector<AudioLanes::Source> out;
        out.reserve(items.size());
        for (const AudioSrcId& item : items)
        {
          // A muted source is not there at all: it must not silence one it overrides.
          if (IsMuted(item.id))
          {
            continue;
          }
          // The name is copied, not borrowed: it points into the publishing
          // plugin and is only guaranteed valid until the next change event.
          out.push_back({item.id.id, item.overrideId.id,
                         item.name != nullptr ? std::string(item.name) : std::string()});
        }
        return out;
      });

  audioOutput_->SetAudioSources(lanes);

  if (debugAudio_)
  {
    printf("Audio sources (%zu):\n", lanes.size());
    for (const AudioLanes::Source& source : lanes)
    {
      // CtlResId packs endpointId in the low word and resId in the high one.
      printf("  %s [endpoint %u, res %u]\n",
             source.name.empty() ? "(unnamed)" : source.name.c_str(),
             static_cast<unsigned int>(source.id),
             static_cast<unsigned int>(source.id >> 32));
      if (source.overrideId != 0)
      {
        printf("    overrides [endpoint %u, res %u]\n",
               static_cast<unsigned int>(source.overrideId),
               static_cast<unsigned int>(source.overrideId >> 32));
      }
    }
  }
}

void MediaPluginHost::Impl::OnGetBackglassRenderer(unsigned int, void* userData,
                                                   void* msgData)
{
  auto* self = static_cast<Impl*>(userData);
  auto* msg = static_cast<GetAncillaryRendererMsg*>(msgData);
  if (self == nullptr || msg == nullptr || msg->window != VPXWINDOW_Backglass)
  {
    return;
  }

  if (msg->count < msg->maxEntryCount && msg->entries != nullptr)
  {
    msg->entries[msg->count] = AncillaryRendererDef{
        .id = "PPUCBackglass",
        .name = "PPUC Backglass",
        .description = "PPUC SDL backglass renderer",
        .context = self,
        .Render = &RenderBackglass,
    };
  }
  msg->count++;
}







void MediaPluginHost::Impl::GetVpxInfo(VPXInfo* info)
{
  if (info == nullptr || instance_ == nullptr)
  {
    return;
  }
  info->path = instance_->pluginDir_.c_str();
  info->prefPath = instance_->prefPath_.c_str();
}

void MediaPluginHost::Impl::GetTableInfo(VPXTableInfo* info)
{
  if (info == nullptr || instance_ == nullptr)
  {
    return;
  }
  info->path = instance_->tablePath_.c_str();
  info->tableWidth = 0.0f;
  info->tableHeight = 0.0f;
}

double MediaPluginHost::Impl::GetGameTime()
{
  if (instance_ == nullptr)
  {
    return static_cast<double>(SDL_GetTicks()) / 1000.0;
  }
  return static_cast<double>(instance_->gameClock_.NowMs()) / 1000.0;
}

VPXTexture MediaPluginHost::Impl::CreateTexture(uint8_t* rawData, int size)
{
  if (rawData == nullptr || size <= 0)
  {
    return nullptr;
  }

  SDL_IOStream* io = SDL_IOFromConstMem(rawData, size);
  if (io == nullptr)
  {
    return nullptr;
  }
  SDL_Surface* surface = IMG_Load_IO(io, true);
  if (surface == nullptr)
  {
    return nullptr;
  }
  SDL_Surface* converted = SDL_ConvertSurface(surface, SDL_PIXELFORMAT_RGBA32);
  SDL_DestroySurface(surface);
  if (converted == nullptr)
  {
    return nullptr;
  }

  auto* hostTexture = new HostTexture();
  hostTexture->width = converted->w;
  hostTexture->height = converted->h;
  hostTexture->format = VPXTEXFMT_sRGBA8;
  hostTexture->pixels.resize(static_cast<size_t>(converted->w) *
                             static_cast<size_t>(converted->h) * 4u);
  for (int y = 0; y < converted->h; ++y)
  {
    const auto* src = static_cast<const uint8_t*>(converted->pixels) +
                      static_cast<size_t>(y) * converted->pitch;
    auto* dst = hostTexture->pixels.data() +
                static_cast<size_t>(y) * static_cast<size_t>(converted->w) * 4u;
    std::memcpy(dst, src, static_cast<size_t>(converted->w) * 4u);
  }
  hostTexture->dirty = true;
  SDL_DestroySurface(converted);
  return hostTexture;
}

void MediaPluginHost::Impl::UpdateTexture(VPXTexture* texture, int width,
                                          int height, VPXTextureFormat format,
                                          const void* image)
{
  if (texture == nullptr || width <= 0 || height <= 0)
  {
    return;
  }

  auto* hostTexture = static_cast<HostTexture*>(*texture);
  if (hostTexture == nullptr)
  {
    hostTexture = new HostTexture();
    *texture = hostTexture;
  }

  std::lock_guard<std::mutex> lock(hostTexture->mutex);
  const size_t size =
      static_cast<size_t>(width) * static_cast<size_t>(height) *
      static_cast<size_t>(BytesPerPixel(format));
  hostTexture->width = width;
  hostTexture->height = height;
  hostTexture->format = format;
  hostTexture->pixels.resize(size);
  if (image != nullptr)
  {
    std::memcpy(hostTexture->pixels.data(), image, size);
  }
  hostTexture->dirty = true;
}

void MediaPluginHost::Impl::UpdateTextureFromFrame(Media media, MediaFrame frame, VPXTexture* texture)
{
#ifdef PPUC_HAS_VPXHOST_MEDIA
  const uint8_t* pixels = nullptr;
  unsigned int width = 0;
  unsigned int height = 0;
  if (texture != nullptr && vpxhost::MediaService::FramePixels(media, frame, &pixels, &width, &height))
  {
    UpdateTexture(texture, static_cast<int>(width), static_cast<int>(height), VPXTextureFormat::VPXTEXFMT_sRGBA8,
                  pixels);
  }
#else
  (void)media;
  (void)frame;
  (void)texture;
#endif
}

VPXTextureInfo* MediaPluginHost::Impl::GetTextureInfo(VPXTexture texture)
{
  auto* hostTexture = static_cast<HostTexture*>(texture);
  if (hostTexture == nullptr)
  {
    return nullptr;
  }

  static thread_local VPXTextureInfo info;
  std::lock_guard<std::mutex> lock(hostTexture->mutex);
  info.width = static_cast<unsigned int>(hostTexture->width);
  info.height = static_cast<unsigned int>(hostTexture->height);
  info.format = hostTexture->format;
  info.data = hostTexture->pixels.data();
  return &info;
}

void MediaPluginHost::Impl::DeleteTexture(VPXTexture texture)
{
  auto* hostTexture = static_cast<HostTexture*>(texture);
  if (hostTexture == nullptr)
  {
    return;
  }
  if (g_drawingThread == std::thread::id() || std::this_thread::get_id() == g_drawingThread)
  {
    DestroyHostTexture(hostTexture);
    return;
  }
  std::lock_guard<std::mutex> lock(g_deadTexturesMutex);
  g_deadTextures.push_back(hostTexture);
}

int MediaPluginHost::Impl::RenderBackglass(VPXRenderContext2D*, void*)
{
  return true;
}

void MediaPluginHost::Impl::DrawImage(VPXRenderContext2D* ctx,
                                      VPXTexture texture, float tintR,
                                      float tintG, float tintB, float alpha,
                                      float texX, float texY, float texW,
                                      float texH, float, float, float,
                                      float srcX, float srcY, float srcW,
                                      float srcH)
{
  auto* self = ctx == nullptr ? nullptr : static_cast<Impl*>(ctx->rendererData);
  auto* hostTexture = static_cast<HostTexture*>(texture);
  if (self == nullptr || self->backglassRenderer_ == nullptr ||
      hostTexture == nullptr)
  {
    return;
  }
  self->backglassFrameDrewImage_ = true;

  std::lock_guard<std::mutex> lock(hostTexture->mutex);
  if (hostTexture->width <= 0 || hostTexture->height <= 0 ||
      hostTexture->pixels.empty())
  {
    return;
  }

  const bool recreateTexture =
      hostTexture->sdlTexture == nullptr ||
      hostTexture->sdlRenderer != self->backglassRenderer_ ||
      hostTexture->sdlTextureWidth != hostTexture->width ||
      hostTexture->sdlTextureHeight != hostTexture->height ||
      hostTexture->sdlTextureFormat != hostTexture->format;
  if (recreateTexture || hostTexture->dirty)
  {
    SDL_FlushRenderer(self->backglassRenderer_);
  }

  if (recreateTexture)
  {
    if (hostTexture->sdlTexture != nullptr)
    {
      SDL_DestroyTexture(hostTexture->sdlTexture);
      hostTexture->sdlTexture = nullptr;
      hostTexture->sdlRenderer = nullptr;
    }
    hostTexture->sdlTexture = SDL_CreateTexture(
        self->backglassRenderer_, SdlFormat(hostTexture->format),
        SDL_TEXTUREACCESS_STATIC, hostTexture->width, hostTexture->height);
    if (hostTexture->sdlTexture == nullptr)
    {
      return;
    }
    hostTexture->sdlRenderer = self->backglassRenderer_;
    hostTexture->sdlTextureWidth = hostTexture->width;
    hostTexture->sdlTextureHeight = hostTexture->height;
    hostTexture->sdlTextureFormat = hostTexture->format;
    SDL_SetTextureBlendMode(hostTexture->sdlTexture, SDL_BLENDMODE_BLEND);
  }
  if (hostTexture->dirty)
  {
    SDL_UpdateTexture(hostTexture->sdlTexture, nullptr,
                      hostTexture->pixels.data(),
                      hostTexture->width * BytesPerPixel(hostTexture->format));
    hostTexture->dirty = false;
  }

  SDL_FRect src{texX, texY, texW, texH};
  SDL_FRect dst = ScaleSourceRectToOutput(ctx, srcX, srcY, srcW, srcH);
  SDL_SetTextureColorMod(hostTexture->sdlTexture, FloatToByte(tintR),
                         FloatToByte(tintG), FloatToByte(tintB));
  SDL_SetTextureAlphaMod(hostTexture->sdlTexture, FloatToByte(alpha));
  SDL_RenderTexture(self->backglassRenderer_, hostTexture->sdlTexture, &src,
                    &dst);
}

void MediaPluginHost::Impl::DrawSegDisplay(
    VPXRenderContext2D* ctx, VPXSegDisplayRenderStyle style,
    VPXSegDisplayHint, VPXTexture, float, float, float, float, float, float,
    float, float, float, float, float, SegElementType type, const float* state,
    float dispTintR, float dispTintG, float dispTintB, float brightness,
    float alpha, float, float, float, float, float srcX, float srcY,
    float srcW, float srcH)
{
  auto* self = ctx == nullptr ? nullptr : static_cast<Impl*>(ctx->rendererData);
  if (self == nullptr || self->backglassRenderer_ == nullptr ||
      state == nullptr || alpha <= 0.0f)
  {
    return;
  }

  SDL_FRect dst = ScaleSourceRectToOutputBottomOrigin(ctx, srcX, srcY, srcW,
                                                      srcH);
  if (dst.w <= 0.0f || dst.h <= 0.0f)
  {
    return;
  }

  int segmentCount = 16;
  switch (type)
  {
    case CTLPI_SEG_LAYOUT_7:
      segmentCount = 7;
      break;
    case CTLPI_SEG_LAYOUT_7C:
    case CTLPI_SEG_LAYOUT_7D:
      segmentCount = 8;
      break;
    case CTLPI_SEG_LAYOUT_9:
      segmentCount = 9;
      break;
    case CTLPI_SEG_LAYOUT_9C:
      segmentCount = 10;
      break;
    case CTLPI_SEG_LAYOUT_14:
      segmentCount = 14;
      break;
    case CTLPI_SEG_LAYOUT_14D:
      segmentCount = 15;
      break;
    case CTLPI_SEG_LAYOUT_14DC:
    case CTLPI_SEG_LAYOUT_16:
    default:
      segmentCount = 16;
      break;
  }

  SDL_SetRenderDrawBlendMode(self->backglassRenderer_, SDL_BLENDMODE_ADD);
  const float thickness = std::max(1.0f, std::min(dst.w, dst.h) * 0.052f);
  const float glow = std::clamp(self->options_.b2sSegmentGlow, 0.0f, 4.0f);
  const float glowThickness =
      std::max(thickness * (1.8f + glow * 0.75f),
               std::min(dst.w, dst.h) * (0.055f + glow * 0.035f));
  const float segmentAngle =
      std::clamp(self->options_.b2sSegmentAngleDegrees, -30.0f, 30.0f);
  const float skew = -std::tan(segmentAngle * kPi / 180.0f);
  for (int i = 0; i < segmentCount; ++i)
  {
    if (state[i] <= 0.01f)
    {
      continue;
    }
    const SDL_FColor color =
        SegmentColor(style, dispTintR, dispTintG, dispTintB, state[i],
                     brightness, alpha);
    if (glow > 0.0f)
    {
      DrawSegmentByIndex(self->backglassRenderer_, i, dst, glowThickness,
                         ScaleColorAlpha(color, 0.11f * glow), skew);
    }
    if (self->options_.b2sSegmentSmoothing)
    {
      DrawSegmentByIndex(self->backglassRenderer_, i, dst, thickness * 1.35f,
                         ScaleColorAlpha(color, 0.32f), skew);
    }
    DrawSegmentByIndex(self->backglassRenderer_, i, dst, thickness, color,
                       skew);
  }
  SDL_SetRenderDrawBlendMode(self->backglassRenderer_, SDL_BLENDMODE_BLEND);
  self->backglassFrameDrewImage_ = true;
}


bool MediaPluginHost::Impl::EnsureB2SServer()
{
  if (!options_.enableB2S)
  {
    return false;
  }
  if (b2sServer_.IsValid())
  {
    return true;
  }

  const ScriptClassDef* classDef = bus_.ComOverride("B2S.Server");
  if (classDef == nullptr || classDef->CreateObject == nullptr)
  {
    if (!loggedB2SServerUnavailable_)
    {
      std::printf("B2S server is not available from plugin script API\n");
      loggedB2SServerUnavailable_ = true;
    }
    return false;
  }

  if (!b2sServer_.Create(classDef))
  {
    std::printf("B2S server object creation failed\n");
    return false;
  }
  return true;
}

void MediaPluginHost::Impl::ReleaseB2SServer() { b2sServer_.Release(); }

bool MediaPluginHost::Impl::CallB2SMember(
    const char* name, std::initializer_list<const char*> argTypes,
    ScriptVariant* args)
{
  return EnsureB2SServer() && b2sServer_.Call(name, argTypes, args);
}

// Only 'L' becomes B2SSetData. B2S has one script channel, its lamp channel:
// B2SSetData(id) writes lamp id, and a bulb with a B2SID is a lamp bulb of that
// number. So a lamp event there is what it says, and it is how a rule lights
// an EM backglass's B2SIDs (ppuc.pupTrigger('L', id, value), the value
// matched against a bulb's B2SValue).
//
// 'S' and 'G' used to go the same way and lit the lamp of their number:
// solenoid 5 flashed lamp 5's bulb, GI string 2 lit lamp 2's. A B2S binds
// solenoids and GI strings through the controller's state sources instead --
// libpinmame's for a ROM, PPUC's for a ROM-less game (PublishOutputStates) --
// and there is no B2SSetData that addresses them.
void MediaPluginHost::Impl::DispatchB2SEvent(const PpucPluginEvent& event)
{
  if (!options_.enableB2S)
  {
    return;
  }
  if (event.type != 'L')
  {
    return;
  }

  ScriptVariant args[2] = {};
  args[0].vInt = event.index;
  args[1].vInt = event.value;
  CallB2SMember("B2SSetData", {"int", "int"}, args);
}

void MediaPluginHost::Impl::DispatchB2SSegmentDigit(
    const B2SSegmentDigitMsg& digit)
{
  if (!options_.enableB2S)
  {
    return;
  }
  if (options_.debug)
  {
    auto it = debugLastB2SSegmentDigit_.find(digit.digit);
    if (it == debugLastB2SSegmentDigit_.end() || it->second != digit.value)
    {
      debugLastB2SSegmentDigit_[digit.digit] = digit.value;
      std::printf("B2S dispatch score digit: digit=%d value=%d\n",
                  digit.digit, digit.value);
    }
  }
  ScriptVariant args[2] = {};
  args[0].vInt = digit.digit;
  args[1].vInt = digit.value;
  CallB2SMember("B2SSetScoreDigit", {"int", "int"}, args);
}

void MediaPluginHost::Impl::DispatchB2SPlayerScore(
    const B2SPlayerScoreMsg& score)
{
  if (!options_.enableB2S)
  {
    return;
  }
  ScriptVariant args[2] = {};
  args[0].vInt = score.player;
  args[1].vInt = score.score;
  CallB2SMember("B2SSetScorePlayer", {"int", "int"}, args);
}


bool MediaPluginHost::Impl::EnsureBackglassWindow()
{
  if (backglassWindow_ != nullptr && backglassRenderer_ != nullptr)
  {
    return true;
  }
  if (!sdlVideoInitialized_)
  {
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
    {
      std::printf("SDL video init failed for media backglass: %s\n",
                  SDL_GetError());
      return false;
    }
    sdlVideoInitialized_ = true;
  }

  const int width =
      options_.backglassWidth > 0 ? options_.backglassWidth
                                  : kDefaultBackglassWidth;
  const int height =
      options_.backglassHeight > 0 ? options_.backglassHeight
                                   : kDefaultBackglassHeight;
  backglassWindow_ =
      SDL_CreateWindow("PPUC Backglass", width, height, SDL_WINDOW_HIDDEN);
  if (backglassWindow_ == nullptr)
  {
    std::printf("Media backglass window creation failed: %s\n", SDL_GetError());
    return false;
  }
  // A cabinet has no mouse. On a machine configured for B2S or PUP instead of a
  // translite this is the only place SDL video starts, so hiding the cursor
  // alongside the translite never reaches it.
  //
  // Deliberately not conditional on a screen having been chosen. It was, and
  // backglassScreen is -1 whenever ppuc.ini names no translite_screen -- which
  // is the ordinary case -- so the cursor sat in the corner of every B2S
  // backglass. Which screen the backglass lands on and whether a cabinet wants
  // a mouse pointer are not the same question.
  if (!options_.windowed)
  {
    SDL_HideCursor();
  }
  if (options_.backglassScreen >= 0)
  {
    SDL_SetWindowFullscreenMode(backglassWindow_, nullptr);
  }
  SDL_ShowWindow(backglassWindow_);

  const char* rendererName = nullptr;
#if defined(__APPLE__)
  rendererName = "opengl";
#endif
  backglassRenderer_ = SDL_CreateRenderer(backglassWindow_, rendererName);
  if (backglassRenderer_ == nullptr && rendererName != nullptr)
  {
    std::printf("Media backglass %s renderer creation failed: %s\n",
                rendererName, SDL_GetError());
    backglassRenderer_ = SDL_CreateRenderer(backglassWindow_, nullptr);
  }
  if (backglassRenderer_ == nullptr)
  {
    std::printf("Media backglass renderer creation failed: %s\n",
                SDL_GetError());
    SDL_DestroyWindow(backglassWindow_);
    backglassWindow_ = nullptr;
    return false;
  }
  // The display's refresh rate, up to 60: more is never seen in a video of
  // 30, and a callout moves smoothly at 60.
  float refresh = 60.0f;
  if (const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(backglassWindow_));
      mode != nullptr && mode->refresh_rate > 1.0f)
  {
    refresh = std::min(mode->refresh_rate, 60.0f);
  }
  backglassFrameNs_ = static_cast<uint64_t>(1e9 / refresh);
  nextBackglassFrameNs_ = 0;
  std::printf("Media backglass renderer: %s, %.0f frames a second\n",
              SDL_GetRendererName(backglassRenderer_), refresh);
  return true;
}

void MediaPluginHost::Impl::DestroyBackglassWindow()
{
  if (backglassRenderer_ != nullptr)
  {
    SDL_DestroyRenderer(backglassRenderer_);
    backglassRenderer_ = nullptr;
  }
  if (backglassWindow_ != nullptr)
  {
    SDL_DestroyWindow(backglassWindow_);
    backglassWindow_ = nullptr;
  }
}

MediaPluginHost::MediaPluginHost(AudioOutput* audioOutput, PluginBus& bus)
    : impl_(std::make_unique<Impl>(audioOutput, bus))
{
}

MediaPluginHost::~MediaPluginHost() = default;

bool MediaPluginHost::Initialize(const Options& options,
                                 std::string* errorMessage)
{
  return impl_->Initialize(options, errorMessage);
}

void MediaPluginHost::Shutdown() { impl_->Shutdown(); }

void MediaPluginHost::SetGameInfo(const char* gameId, uint64_t hardwareGen)
{
  impl_->SetGameInfo(gameId, hardwareGen);
}

void MediaPluginHost::OnGameStart() { impl_->OnGameStart(); }

void MediaPluginHost::OnGameEnd() { impl_->OnGameEnd(); }

void MediaPluginHost::SetGamePaused(bool paused) { impl_->SetGamePaused(paused); }

void MediaPluginHost::QueueEvent(char source, int id, int value)
{
  impl_->QueueEvent(source, id, value);
}

void MediaPluginHost::SetLampState(int number, uint8_t state) { impl_->SetLampState(number, state); }

void MediaPluginHost::SetSolenoidState(int number, uint8_t state) { impl_->SetSolenoidState(number, state); }

void MediaPluginHost::SetGIState(int string, uint8_t level) { impl_->SetGIState(string, level); }

void MediaPluginHost::SetOverlayDraw(OverlayDraw draw) { impl_->SetOverlayDraw(std::move(draw)); }
void MediaPluginHost::SetB2SSceneRect(SceneRect rect) { impl_->SetB2SSceneRect(std::move(rect)); }

void MediaPluginHost::SetSceneHidden(bool hidden) { impl_->SetSceneHidden(hidden); }

bool MediaPluginHost::HasBackglass() const { return impl_->HasBackglass(); }

SDL_Window* MediaPluginHost::BackglassWindow() const { return impl_->BackglassWindow(); }

void MediaPluginHost::QueueSegmentDisplay(int digit, int value)
{
  impl_->QueueSegmentDisplay(digit, value);
}

void MediaPluginHost::QueuePlayerScore(int player, int score)
{
  impl_->QueuePlayerScore(player, score);
}

void MediaPluginHost::TriggerSerumScene(uint16_t id)
{
  impl_->TriggerSerumScene(id);
}

void MediaPluginHost::QueueDmdTrigger(uint16_t id)
{
  impl_->QueueDmdTrigger(id);
}

void MediaPluginHost::PublishDmdFrame(const uint8_t* pData, int depth, int width, int height)
{
  impl_->PublishDmdFrame(pData, depth, width, height);
}

void MediaPluginHost::SetDmdOutput(DmdSampler::Output output) { impl_->SetDmdOutput(std::move(output)); }

void MediaPluginHost::OnSoundCommand(int boardNo, int cmd)
{
  impl_->OnSoundCommand(boardNo, cmd);
}

bool MediaPluginHost::SendSoundCommand(int boardNo, uint32_t cmd, std::string* error)
{
  return impl_->SendSoundCommand(boardNo, cmd, error);
}

void MediaPluginHost::Process() { impl_->Process(); }
