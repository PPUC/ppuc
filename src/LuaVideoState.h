#pragma once

// The state of the video modes inside LuaRulesEngine (LuaVideoApi.cpp), here so
// that LuaRulesEngine.cpp can destroy it.

#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "LuaRulesEngine.h"
#include "scoreboard/ScoreboardModel.h"

struct LuaRulesEngine::VideoState
{
  // The runtime's internal table and the graphics table `g`, in the registry.
  int internalRef = -2;  // LUA_NOREF
  int graphicsRef = -2;

  bool active = false;
  std::string name;
  std::string folder;  // its pictures and sounds: scoreboard/video/<folder>/ (its name by default)
  bool board = false;
  int width = 640;
  int height = 360;
  uint64_t startMs = 0;
  uint64_t lastMs = 0;
  uint64_t limitMs = 60000;
  // Time not yet stepped, in seconds.
  double accumulator = 0;
  // The feed's count of shown frames when the last frame was drawn: the next
  // is drawn once the drawing thread has shown it.
  uint64_t shownSeen = 0;
  bool drawnOnce = false;
  // An error of the mode's load(), raised inside video.start: it ends the
  // mode on the next update.
  std::string failure;
  // When a mode last took too long, for not saying it every frame.
  uint64_t slowSaidMs = 0;

  // The mode's pictures (names in its folder) and the cell size of those
  // that are sprite sheets.
  std::vector<std::string> images;
  std::unordered_map<std::string, std::pair<int, int>> sheets;
  // g.blend("add") for what draw() draws after it.
  bool additive = false;

  // Switch number -> button name ("left", "right", "launch", "lockbar", ...).
  std::unordered_map<int, std::string> buttons;

  // The frame draw() is recording, with the transforms of g.push/translate/scale.
  scoreboard::VideoFrame frame;
  struct Transform
  {
    float tx = 0;
    float ty = 0;
    float scale = 1;
  };
  std::vector<Transform> transforms{Transform{}};
  bool recording = false;
};
