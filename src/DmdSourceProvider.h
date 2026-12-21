#pragma once

// PPUC's own DMD as a display source on the plugin bus, for a ROM-less game:
// its frames are drawn by PPUC (DmdCanvas) instead of coming from libpinmame,
// and published here so that the plugins treat them as they treat a ROM's.
// Serum and VNI colorize them, PUP identifies them for its triggers, DMDUtil
// sends them to the real displays.
//
// Publish() may run on any thread and never waits. Advertise() and the
// destructor run on the plugin API thread.

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

struct MsgPluginAPI;

class DmdSourceProvider
{
 public:
  DmdSourceProvider(const MsgPluginAPI& api, uint32_t endpointId);
  ~DmdSourceProvider();

  DmdSourceProvider(const DmdSourceProvider&) = delete;
  DmdSourceProvider& operator=(const DmdSourceProvider&) = delete;

  // A frame, one byte per dot, depth 2 (0..3) or 4 (0..15).
  void Publish(const uint8_t* pixels, int width, int height, int depth);

  // Advertises the display with the first frame, and again when its size or
  // depth changes. Call on every pass of the plugin API thread.
  void Advertise();

 private:
  struct Impl;

  static constexpr int kMaxDots = 256 * 64;
  static constexpr int kSlots = 4;
  struct Slot
  {
    std::array<uint8_t, kMaxDots> pixels{};
    int width = 0;
    int height = 0;
    int depth = 0;
    unsigned int frameId = 0;
  };

  static struct DisplayFrame GetIdentifyFrame(void* context);
  static struct DisplayFrame GetRenderFrame(void* context);

  std::unique_ptr<Impl> m_impl;

  // The writer fills the slot after the newest and then publishes it, so a
  // reader holding the newest has three frames' time to finish with it.
  std::array<Slot, kSlots> m_slots;
  std::atomic<int> m_newest{-1};
  unsigned int m_nextFrameId = 1;

  int m_advertisedWidth = 0;
  int m_advertisedHeight = 0;
  int m_advertisedDepth = 0;

  std::mutex m_renderMutex;
  std::vector<float> m_renderFrame;
  unsigned int m_renderFrameId = 0;
};
