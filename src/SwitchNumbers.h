#pragma once

// PPUC's switch numbers and PinMAME's.
//
// PPUC and its bus know the switches 0 to 255. PinMAME numbers what a machine
// has beside its switch matrix 0 and below: the coin door buttons of a SAM are
// -3 to 0, the tilt -7, a System 6's Advance -7. These are the numbers of the
// VPX scripts (sam.vbs, s6.vbs ...). They fold into the top of PPUC's range:
//
//     PPUC   240  241  242  243 ... 247  248 ... 255
//     PinMAME  0   -1   -2   -3 ...  -7   -8 ... -15
//
// In io-boards.yaml a switch may be written either way (libppuc,
// SwitchNumbers.h, which does the same sum); behind it, in the rules, the
// logs and on the bus, it is always PPUC's number. 200 to 239 are a machine's
// own switches, which no ROM knows.
//
// Depends on nothing: the tests use it as it is.

constexpr int kFirstLocalSwitch = 200;
constexpr int kLastLocalSwitch = 239;
// PinMAME's switch 0.
constexpr int kPinmameZeroSwitch = 240;

constexpr bool IsLocalSwitch(int number) { return number >= kFirstLocalSwitch && number <= kLastLocalSwitch; }

constexpr int ToPinmameSwitch(int number) { return number < kPinmameZeroSwitch ? number : kPinmameZeroSwitch - number; }

// A number as the VPX scripts write it, negative or 0, to PPUC's.
constexpr int FromPinmameSwitch(int number) { return number > 0 ? number : kPinmameZeroSwitch - number; }
