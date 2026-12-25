#include "runtime/InterceptorOutputs.h"

#include <utility>

void InterceptorOutputs::SetClock(Clock clock)
{
  std::lock_guard<std::mutex> lock(m_mutex);
  m_clock = std::move(clock);
}

void InterceptorOutputs::SetPulseClock(Clock clock)
{
  std::lock_guard<std::mutex> lock(m_mutex);
  m_pulseClock = std::move(clock);
}

std::chrono::steady_clock::time_point InterceptorOutputs::Now() const
{
  return m_clock ? m_clock() : std::chrono::steady_clock::now();
}

std::chrono::steady_clock::time_point InterceptorOutputs::PulseNow() const
{
  return m_pulseClock ? m_pulseClock() : Now();
}

uint8_t InterceptorOutputs::EngineCoil(int number) const
{
  const auto it = m_engineCoils.find(number);
  return it == m_engineCoils.end() ? 0 : it->second;
}

uint8_t InterceptorOutputs::EngineLampLevel(int number) const
{
  const auto it = m_engineLamps.find(number);
  return it == m_engineLamps.end() ? 0 : it->second;
}

void InterceptorOutputs::ShowSteadyLamp(const Sink& sink, int number) const
{
  const auto it = m_lampOverrides.find(number);
  if (it == m_lampOverrides.end())
  {
    sink.SetLampLevel(number, EngineLampLevel(number));
  }
  else
  {
    sink.SetLamp(number, it->second);
  }
}

void InterceptorOutputs::ApplyEngineCoil(const Sink& sink, int number, uint8_t state, bool drive)
{
  std::lock_guard<std::mutex> lock(m_mutex);
  m_engineCoils[number] = state == 0 ? 0 : 1;
  if (!drive)
  {
    return;
  }
  const auto now = PulseNow();
  const auto pulseIt = m_coilPulses.find(number);
  if (m_coilHolds.count(number) != 0 || (pulseIt != m_coilPulses.end() && now < pulseIt->second.until))
  {
    sink.DriveSolenoid(number, 1);
    return;
  }
  sink.DriveSolenoid(number, state == 0 ? 0 : 1);
}

void InterceptorOutputs::ApplyEngineLamp(const Sink& sink, int number, uint8_t state)
{
  ApplyEngineLampLevel(sink, number, state == 0 ? 0 : 255);
}

void InterceptorOutputs::ApplyEngineLampLevel(const Sink& sink, int number, uint8_t level)
{
  std::lock_guard<std::mutex> lock(m_mutex);
  m_engineLamps[number] = level;
  if (m_lampBlinks.find(number) != m_lampBlinks.end() || m_lampOverrides.find(number) != m_lampOverrides.end())
  {
    return;
  }
  sink.SetLampLevel(number, level);
}

void InterceptorOutputs::PulseCoil(const Sink& sink, int number, uint32_t durationMs)
{
  std::lock_guard<std::mutex> lock(m_mutex);
  const auto now = PulseNow();
  auto& pulse = m_coilPulses[number];
  const auto until = now + std::chrono::milliseconds(durationMs == 0 ? 1 : durationMs);
  if (until > pulse.until)
  {
    pulse.until = until;
  }
  sink.DriveSolenoid(number, 1);
}

void InterceptorOutputs::SetCoil(const Sink& sink, int number, uint8_t state)
{
  std::lock_guard<std::mutex> lock(m_mutex);
  if (state != 0)
  {
    m_coilHolds.insert(number);
    sink.DriveSolenoid(number, 1);
    return;
  }
  m_coilHolds.erase(number);
  m_coilPulses.erase(number);
  sink.DriveSolenoid(number, EngineCoil(number));
}

void InterceptorOutputs::StartBlinkLamp(const Sink& sink, int number, uint32_t onMs, uint32_t offMs)
{
  std::lock_guard<std::mutex> lock(m_mutex);
  const uint32_t normalizedOnMs = onMs == 0 ? 250 : onMs;
  const uint32_t normalizedOffMs = offMs == 0 ? 250 : offMs;
  const auto existing = m_lampBlinks.find(number);
  if (existing != m_lampBlinks.end())
  {
    existing->second.onMs = normalizedOnMs;
    existing->second.offMs = normalizedOffMs;
    return;
  }

  auto& blink = m_lampBlinks[number];
  blink.onMs = normalizedOnMs;
  blink.offMs = normalizedOffMs;
  blink.outputOn = true;
  blink.nextToggle = Now() + std::chrono::milliseconds(blink.onMs);
  sink.SetLamp(number, 1);
}

void InterceptorOutputs::StopBlinkLamp(const Sink& sink, int number)
{
  std::lock_guard<std::mutex> lock(m_mutex);
  m_lampBlinks.erase(number);
  ShowSteadyLamp(sink, number);
}

void InterceptorOutputs::SetLamp(const Sink& sink, int number, uint8_t state)
{
  std::lock_guard<std::mutex> lock(m_mutex);
  m_lampBlinks.erase(number);
  m_lampOverrides[number] = state == 0 ? 0 : 1;
  sink.SetLamp(number, state == 0 ? 0 : 1);
}

void InterceptorOutputs::ReleaseLamp(const Sink& sink, int number)
{
  std::lock_guard<std::mutex> lock(m_mutex);
  m_lampBlinks.erase(number);
  m_lampOverrides.erase(number);
  ShowSteadyLamp(sink, number);
}

void InterceptorOutputs::Service(const Sink& sink)
{
  std::lock_guard<std::mutex> lock(m_mutex);
  const auto now = Now();
  const auto pulseNow = PulseNow();

  auto coilIt = m_coilPulses.begin();
  while (coilIt != m_coilPulses.end())
  {
    if (pulseNow >= coilIt->second.until)
    {
      const int number = coilIt->first;
      coilIt = m_coilPulses.erase(coilIt);
      if (m_coilHolds.count(number) != 0)
      {
        continue;  // still held by a rule
      }
      sink.DriveSolenoid(number, EngineCoil(number));
    }
    else
    {
      ++coilIt;
    }
  }

  for (auto& entry : m_lampBlinks)
  {
    LampBlink& blink = entry.second;
    if (now < blink.nextToggle)
    {
      continue;
    }

    blink.outputOn = !blink.outputOn;
    blink.nextToggle = now + std::chrono::milliseconds(blink.outputOn ? blink.onMs : blink.offMs);
    sink.SetLamp(entry.first, blink.outputOn ? 1 : 0);
  }
}

void InterceptorOutputs::Reassert(const Sink& sink)
{
  std::lock_guard<std::mutex> lock(m_mutex);
  for (const auto& [number, level] : m_engineLamps)
  {
    if (m_lampBlinks.find(number) == m_lampBlinks.end() && m_lampOverrides.find(number) == m_lampOverrides.end())
    {
      sink.SetLampLevel(number, level);
    }
  }
  for (const auto& [number, state] : m_lampOverrides)
  {
    if (m_lampBlinks.find(number) == m_lampBlinks.end())
    {
      sink.SetLamp(number, state);
    }
  }
  for (const auto& [number, blink] : m_lampBlinks)
  {
    sink.SetLamp(number, blink.outputOn ? 1 : 0);
  }
  for (const int number : m_coilHolds)
  {
    sink.DriveSolenoid(number, 1);
  }
}

void InterceptorOutputs::HandleAction(const Sink& sink, const RulesAction& action)
{
  switch (action.type)
  {
    case RulesActionType::SendSwitchToCpu:
      if (sendSwitch)
      {
        sendSwitch(action.number, action.state);
      }
      break;
    case RulesActionType::PulseCoil:
      PulseCoil(sink, action.number, action.durationMs);
      break;
    case RulesActionType::SetCoil:
      SetCoil(sink, action.number, action.state);
      break;
    case RulesActionType::StartBlinkLamp:
      StartBlinkLamp(sink, action.number, action.onMs, action.offMs);
      break;
    case RulesActionType::StopBlinkLamp:
      StopBlinkLamp(sink, action.number);
      break;
    case RulesActionType::SetLamp:
      SetLamp(sink, action.number, action.state);
      break;
    case RulesActionType::ReleaseLamp:
      ReleaseLamp(sink, action.number);
      break;
    case RulesActionType::GrantBallSave:
      if (grantBallSave)
      {
        grantBallSave(action.durationMs);
      }
      break;
    case RulesActionType::HoldBallSearch:
      if (holdBallSearch)
      {
        holdBallSearch(action.state != 0);
      }
      break;
  }
}
