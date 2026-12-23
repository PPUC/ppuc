#pragma once

#include <cstdint>
#include <map>
#include <mutex>
#include <utility>
#include <vector>

#include "PPUC_structs.h"
#include "plugins/LedStripPlugin.h"
#include "plugins/MsgPlugin.h"

// The LED strings on the PPUC/CPU (`cpuLedStripes`), from libppuc to the plugin
// bus (docs/DMD_BOARD_LEDS.md). libppuc decides what they show and says so from
// a thread of its own; the bus belongs to the main loop. In between, only the
// latest effect of each segment counts.
class CpuLedBridge
{
 public:
  // From any thread.
  void Push(const PPUCCpuLedEffect& effect);

  // On the bus's thread. The strips once, after the plugins are loaded.
  void SendStrips(const MsgPluginAPI& api, uint32_t endpointId, const std::vector<PPUCCpuLedStrip>& strips);
  // On the bus's thread, on every pass of the main loop.
  void Process(const MsgPluginAPI& api, uint32_t endpointId);

  static LedStripMsg ToMessage(const PPUCCpuLedStrip& strip);
  static LedStripEffectMsg ToMessage(const PPUCCpuLedEffect& effect);

 private:
  std::mutex m_mutex;
  std::map<std::pair<uint8_t, uint8_t>, PPUCCpuLedEffect> m_pending;
};
