#pragma once

// The one DMD display PPUC renders, picked from the plugin bus and sampled from
// it: the colorizer's output when one runs, otherwise the controller's own
// frames (DmdSourceSelect). Used by PluginEngine, where libpinmame provides the
// display, and by MediaPluginHost for a ROM-less game, where PPUC provides it.
//
// Everything runs on the plugin API thread: the change events arrive there,
// and Sample() must be called from there.

#include <cstdint>
#include <functional>
#include <memory>

struct MsgPluginAPI;

class DmdSampler
{
 public:
  struct Output
  {
    std::function<void(const uint8_t* pData, int depth, int width, int height)> indexed;
    std::function<void(const uint16_t* pData, int width, int height)> rgb16;
    std::function<void(const uint8_t* pData, int width, int height)> rgb24;
  };

  // debug prints the selected display and, once a second, the frame rate.
  DmdSampler(const MsgPluginAPI& api, uint32_t endpointId, bool debug);
  ~DmdSampler();

  DmdSampler(const DmdSampler&) = delete;
  DmdSampler& operator=(const DmdSampler&) = delete;

  // Hands a frame not seen before to the matching output. A pass without a new
  // frame costs a frame id compare.
  void Sample(const Output& output);

  bool HasDmd() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> m_impl;
};
