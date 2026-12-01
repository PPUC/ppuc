#include "vpxplugin/VpxMechs.h"

#include <cmath>

namespace
{
constexpr int kStep = 60;        // sub-steps per 1/60 s of length (PinMAME's MECH_STEP)
constexpr int kFastPulses = 8;   // updates per 1/60 s for a fast mech
constexpr double kPi = 3.14159265358979323846;
}  // namespace

void VpxMechs::Set(int index, int value)
{
  std::lock_guard<std::mutex> lock(m_mutex);
  if (index != 0)
  {
    m_pending[index] = value;
    return;
  }
  if (value <= 0)
  {
    m_pending.clear();
    return;
  }
  auto get = [this](int i) { const auto it = m_pending.find(i); return it == m_pending.end() ? 0 : it->second; };
  Mech mech;
  mech.sol1 = get(1);
  mech.sol2 = get(2);
  if (mech.sol1 < 0) { mech.solInv |= 1; mech.sol1 = -mech.sol1; }
  if (mech.sol2 < 0) { mech.solInv |= 2; mech.sol2 = -mech.sol2; }
  mech.length = get(3) > 0 ? get(3) : 1;
  mech.steps = get(4) > 0 ? get(4) : 1;
  const int type = get(5);
  mech.type = type & 0x1ff;
  // core.vbs passes acc and ret separately; an older table packs them into
  // the type as PinMAME's MECH_ACC(x) / MECH_RET(x).
  mech.acc = get(6) > 0 ? get(6) : ((type & 0x00fffe00) ? ((type >> 9) & 0x7fff) : 1);
  mech.ret = get(7) > 0 ? get(7) : ((type & 0xff000000) ? ((type >> 24) & 0xff) : 1);
  for (int i = 10; i < 10 * 21; i += 10)
  {
    Switch sw{get(i), get(i + 1), get(i + 2), get(i + 3)};
    if (sw.number <= 0) break;
    if (sw.start < 0)  // the old way: a pulse switch as -interval, length
    {
      sw.pulse = -sw.start;
      sw.start = 0;
      sw.end -= 1;
    }
    mech.switches.push_back(sw);
  }
  m_mechs[value] = std::move(mech);
  m_pending.clear();
}

int VpxMechs::Get(int number) const
{
  std::lock_guard<std::mutex> lock(m_mutex);
  const auto it = m_mechs.find(number < 0 ? -number : number);
  if (it == m_mechs.end()) return number < 0 ? 0 : -1;
  if (number < 0) return it->second.ret != 0 ? it->second.speed / it->second.ret : 0;
  return it->second.pos;
}

bool VpxMechs::Empty() const
{
  std::lock_guard<std::mutex> lock(m_mutex);
  return m_mechs.empty();
}

void VpxMechs::Clear()
{
  std::lock_guard<std::mutex> lock(m_mutex);
  m_mechs.clear();
  m_pending.clear();
  m_started = false;
  m_carry = 0.0;
}

void VpxMechs::Update(uint64_t nowMs, const SolenoidFn& solenoid, const SwitchFn& setSwitch)
{
  std::lock_guard<std::mutex> lock(m_mutex);
  if (m_mechs.empty()) return;
  if (!m_started)
  {
    m_started = true;
    m_lastMs = nowMs;
    for (auto& [number, mech] : m_mechs) Step(mech, solenoid, setSwitch);  // the first position
    return;
  }
  if (nowMs <= m_lastMs) return;
  m_carry += static_cast<double>(nowMs - m_lastMs) * 60.0 * kFastPulses / 1000.0;
  m_lastMs = nowMs;
  if (m_carry > 60.0 * kFastPulses) m_carry = 60.0 * kFastPulses;  // after a stall: at most one second
  while (m_carry >= 1.0)
  {
    m_carry -= 1.0;
    for (auto& [number, mech] : m_mechs)
    {
      // a slow mech moves on every eighth fast step
      if ((mech.type & kFast) || mech.counter % kFastPulses == 0) Step(mech, solenoid, setSwitch);
      ++mech.counter;
    }
  }
}

void VpxMechs::Step(Mech& md, const SolenoidFn& solenoid, const SwitchFn& setSwitch)
{
  // the power: -1, 0, 1
  int dir = 0;
  if ((md.type & 0x70) == (kTwoDirSol | kTwoStepSol))  // four step solenoids
  {
    int sol = 0;
    for (int i = 0; i < 4; ++i) sol = (sol << 1) | ((solenoid(md.sol1 + i) ? 1 : 0) ^ (md.solInv & 1));
    if (sol != 0)
    {
      const int left = ((sol << 1) & 0x0f) | ((sol & 0x08) >> 3);
      const int right = (sol >> 1) | ((sol & 0x01) << 3);
      if (md.last == right) dir = 1;
      else if (md.last == left) dir = -1;
      md.last = sol;
    }
  }
  else
  {
    const int sol = ((solenoid(md.sol1) ? 1 : 0) + (md.sol2 != 0 && solenoid(md.sol2) ? 2 : 0)) ^ md.solInv;
    if (md.type & kTwoStepSol) dir = sol != md.last ? 1 : 0;
    else if (md.type & kTwoDirSol) dir = (sol == 1) - (sol == 2);
    else dir = (sol == 1) - (sol == 3);  // one solenoid, or one motor plus a direction solenoid
    md.last = sol;
  }

  // the speed ramps up while powered, down while not
  int speed = md.speed;
  if (dir == 0)
  {
    if (speed > 0) --speed;
    else if (speed < 0) ++speed;
  }
  else if (dir < 0)
  {
    speed -= (speed > 0 ? 1 : 0) + md.ret;
    if (speed < -md.acc * md.ret) speed = -md.acc * md.ret;
  }
  else
  {
    speed += (speed < 0 ? 1 : 0) + md.ret;
    if (speed > md.acc * md.ret) speed = md.acc * md.ret;
  }
  md.speed = speed;
  if (speed == 0 && md.pos >= 0) return;

  // the position
  const int span = md.length * kStep;
  int angle = md.anglePos + speed * kStep / md.acc / md.ret;
  if (md.type & kStopEnd)
  {
    if (angle >= span) angle = span - kStep;
    else if (angle < 0) angle = 0;
  }
  else if (md.type & kReverse)
  {
    if (angle >= 2 * span) angle -= 2 * span;
    else if (angle < 0) angle += 2 * span;
  }
  else
  {
    if (angle >= span) angle -= span;
    else if (angle < 0) angle += span;
  }
  int curr;
  if (md.type & kNonLinear)
    curr = static_cast<int>(span * (1.0 - std::cos(angle * kPi / span)) / 2.0);
  else
    curr = angle >= span ? 2 * span - angle : angle;
  md.anglePos = angle;
  md.pos = curr * md.steps / span;

  // the switches
  int at = (md.type & kLengthSw) ? curr / kStep : md.pos;
  std::map<int, bool> now;
  for (const auto& sw : md.switches) now[sw.number] = false;
  for (const auto& sw : md.switches)
  {
    if (sw.pulse != 0) at %= sw.pulse;
    if (at >= sw.start && at <= sw.end) now[sw.number] = true;
  }
  for (const auto& [number, closed] : now)
  {
    const auto it = md.switchState.find(number);
    if (it == md.switchState.end() || it->second != closed)
    {
      md.switchState[number] = closed;
      setSwitch(number, closed);
    }
  }
}
