#include "CpuLedBridge.h"

#include <algorithm>

void CpuLedBridge::Push(const PPUCCpuLedEffect& effect)
{
  std::lock_guard<std::mutex> lock(m_mutex);
  m_pending[{effect.channel, effect.segment}] = effect;
}

void CpuLedBridge::SendStrips(const MsgPluginAPI& api, uint32_t endpointId, const std::vector<PPUCCpuLedStrip>& strips)
{
  const unsigned int msgId = api.GetMsgID(LEDSTRIPPI_NAMESPACE, LEDSTRIPPI_MSG_SET_STRIP);
  for (const PPUCCpuLedStrip& strip : strips)
  {
    LedStripMsg msg = ToMessage(strip);
    api.BroadcastMsg(endpointId, msgId, &msg);
  }
  api.ReleaseMsgID(msgId);
}

void CpuLedBridge::Process(const MsgPluginAPI& api, uint32_t endpointId)
{
  std::map<std::pair<uint8_t, uint8_t>, PPUCCpuLedEffect> pending;
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_pending.empty())
    {
      return;
    }
    pending.swap(m_pending);
  }
  const unsigned int msgId = api.GetMsgID(LEDSTRIPPI_NAMESPACE, LEDSTRIPPI_MSG_SET_EFFECT);
  for (const auto& [segment, effect] : pending)
  {
    LedStripEffectMsg msg = ToMessage(effect);
    api.BroadcastMsg(endpointId, msgId, &msg);
  }
  api.ReleaseMsgID(msgId);
}

LedStripMsg CpuLedBridge::ToMessage(const PPUCCpuLedStrip& strip)
{
  LedStripMsg msg = {};
  msg.channel = strip.channel;
  msg.leds = strip.amount;
  msg.ledType = strip.ledType;
  msg.brightness = strip.brightness;
  // libppuc refuses a string with more segments.
  msg.segmentCount = static_cast<uint32_t>(std::min<size_t>(strip.segments.size(), LEDSTRIPPI_MAX_SEGMENTS));
  for (uint32_t i = 0; i < msg.segmentCount; i++)
  {
    msg.segments[i].first = strip.segments[i].from;
    msg.segments[i].last = strip.segments[i].to;
  }
  return msg;
}

LedStripEffectMsg CpuLedBridge::ToMessage(const PPUCCpuLedEffect& effect)
{
  LedStripEffectMsg msg = {};
  msg.channel = effect.channel;
  msg.segment = effect.segment;
  msg.mode = effect.mode;
  msg.speed = effect.speed;
  msg.options = effect.options;
  std::copy(std::begin(effect.colors), std::end(effect.colors), msg.colors);
  return msg;
}
