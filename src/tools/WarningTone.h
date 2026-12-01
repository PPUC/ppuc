#pragma once

#include <cmath>
#include <cstdint>
#include <vector>

// The tone the coin door notice (ServiceNotice.h) makes: two short beeps, high
// then low, loud enough to be heard over a running game and short enough not
// to annoy whoever has the door open on purpose. PPUC's own, made here rather
// than taken from a game's sound pack, so every game has it.
//
// Depends on nothing but the standard library.
namespace tools
{

// Mono 16-bit samples at `sampleRate`.
inline std::vector<int16_t> WarningTonePcm(int sampleRate)
{
  struct Beep
  {
    float hz;
    float seconds;
    float pauseAfter;
  };
  static constexpr Beep kBeeps[] = {{1320.0f, 0.11f, 0.06f}, {990.0f, 0.16f, 0.0f}};
  constexpr float kPi = 3.14159265f;
  constexpr float kAmplitude = 0.30f * 32767.0f;
  const float rate = static_cast<float>(sampleRate > 0 ? sampleRate : 44100);
  std::vector<int16_t> pcm;
  for (const Beep& beep : kBeeps)
  {
    const int samples = static_cast<int>(beep.seconds * rate);
    const int ramp = static_cast<int>(0.004f * rate);  // no click at either end
    for (int i = 0; i < samples; ++i)
    {
      float envelope = 1.0f;
      if (i < ramp) envelope = static_cast<float>(i) / static_cast<float>(ramp);
      if (samples - i < ramp) envelope = static_cast<float>(samples - i) / static_cast<float>(ramp);
      // A square-ish wave, as a sound board's beep: the fundamental and its
      // third harmonic.
      const float t = static_cast<float>(i) / rate;
      const float wave = std::sin(2.0f * kPi * beep.hz * t) + 0.3f * std::sin(6.0f * kPi * beep.hz * t);
      pcm.push_back(static_cast<int16_t>(wave / 1.3f * kAmplitude * envelope));
    }
    pcm.insert(pcm.end(), static_cast<size_t>(beep.pauseAfter * rate), 0);
  }
  return pcm;
}

// The same as a WAV file in memory, for a player that opens files.
inline std::vector<uint8_t> WarningToneWav(int sampleRate)
{
  const std::vector<int16_t> pcm = WarningTonePcm(sampleRate);
  const uint32_t dataBytes = static_cast<uint32_t>(pcm.size() * 2);
  std::vector<uint8_t> wav;
  auto put32 = [&wav](uint32_t v)
  {
    for (int i = 0; i < 4; ++i) wav.push_back(static_cast<uint8_t>(v >> (8 * i)));
  };
  auto put16 = [&wav](uint16_t v)
  {
    wav.push_back(static_cast<uint8_t>(v));
    wav.push_back(static_cast<uint8_t>(v >> 8));
  };
  auto tag = [&wav](const char* t) { wav.insert(wav.end(), t, t + 4); };
  tag("RIFF");
  put32(36 + dataBytes);
  tag("WAVE");
  tag("fmt ");
  put32(16);
  put16(1);  // PCM
  put16(1);  // mono
  put32(static_cast<uint32_t>(sampleRate));
  put32(static_cast<uint32_t>(sampleRate) * 2);
  put16(2);
  put16(16);
  tag("data");
  put32(dataBytes);
  for (const int16_t sample : pcm) put16(static_cast<uint16_t>(sample));
  return wav;
}

}  // namespace tools
