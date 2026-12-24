#include "LedStringWalkYaml.h"

#include <yaml-cpp/yaml.h>

#include <cstdio>
#include <exception>
#include <fstream>

namespace
{

template <typename T>
T Read(const YAML::Node& node, const char* key, T fallback)
{
  const YAML::Node value = node[key];
  return value && value.IsScalar() ? value.as<T>() : fallback;
}

// An empty block is written as `{  }`, not as an empty list.
void ReadAssignments(const YAML::Node& stripe, const char* key, LedStringWalk::Kind kind,
                     std::vector<LedStringWalk::Assignment>* pAssignments)
{
  const YAML::Node items = stripe[key];
  if (!items || !items.IsSequence())
  {
    return;
  }
  for (const YAML::Node& item : items)
  {
    LedStringWalk::Assignment assignment;
    assignment.kind = kind;
    assignment.number = Read<int>(item, "number", 0);
    assignment.ledNumber = Read<int>(item, "ledNumber", -1);
    assignment.description = Read<std::string>(item, "description", "");
    const std::string color = Read<std::string>(item, "color", "0");
    try
    {
      assignment.color = static_cast<uint32_t>(std::stoul(color, nullptr, 16));
    }
    catch (const std::exception&)
    {
      assignment.color = 0;
    }
    // One lamp per channel: tested in white, which shows all three.
    if (item["red"] || item["green"] || item["blue"])
    {
      assignment.number = Read<int>(item, "red", 0);
      assignment.green = Read<int>(item, "green", 0);
      assignment.blue = Read<int>(item, "blue", 0);
      assignment.color = 0xFFFFFF;
    }
    pAssignments->push_back(std::move(assignment));
  }
}

}  // namespace

bool LoadLedStringsFromYaml(const std::string& path, std::vector<LedStringWalk::String>* pStrings, std::string* pError)
{
  pStrings->clear();
  try
  {
    const YAML::Node root = YAML::LoadFile(path);
    const YAML::Node stripes = root["ledStripes"];
    if (!stripes || !stripes.IsSequence())
    {
      return true;
    }
    for (const YAML::Node& stripe : stripes)
    {
      LedStringWalk::String string;
      string.board = Read<int>(stripe, "board", 0);
      string.port = Read<int>(stripe, "port", 0);
      string.amount = Read<int>(stripe, "amount", 0);
      string.description = Read<std::string>(stripe, "description", "");
      ReadAssignments(stripe, "lamps", LedStringWalk::Kind::Lamp, &string.assignments);
      ReadAssignments(stripe, "flashers", LedStringWalk::Kind::Flasher, &string.assignments);
      ReadAssignments(stripe, "gi", LedStringWalk::Kind::Gi, &string.assignments);
      pStrings->push_back(std::move(string));
    }
  }
  catch (const std::exception& ex)
  {
    pStrings->clear();
    if (pError) *pError = std::string("failed to read ledStripes from ") + path + ": " + ex.what();
    return false;
  }
  return true;
}

bool CollectNonStringLampNumbers(const std::string& path, std::vector<int>* pNumbers, std::string* pError)
{
  pNumbers->clear();
  try
  {
    const YAML::Node root = YAML::LoadFile(path);
    if (const YAML::Node lampMatrix = root["lampMatrix"]; lampMatrix && lampMatrix.IsMap())
    {
      if (const YAML::Node lamps = lampMatrix["lamps"]; lamps && lamps.IsSequence())
      {
        for (const YAML::Node& lamp : lamps)
        {
          pNumbers->push_back(Read<int>(lamp, "number", 0));
        }
      }
    }
    if (const YAML::Node outputs = root["pwmOutput"]; outputs && outputs.IsSequence())
    {
      for (const YAML::Node& output : outputs)
      {
        if (Read<std::string>(output, "type", "") == "lamp")
        {
          pNumbers->push_back(Read<int>(output, "number", 0));
        }
      }
    }
  }
  catch (const std::exception& ex)
  {
    pNumbers->clear();
    if (pError) *pError = std::string("failed to read lamp numbers from ") + path + ": " + ex.what();
    return false;
  }
  return true;
}

bool WriteLedStringTestConfig(const std::string& sourcePath, const std::string& targetPath,
                              const std::vector<LedStringWalk::Pixel>& pixels, std::string* pError)
{
  try
  {
    YAML::Node root = YAML::LoadFile(sourcePath);
    YAML::Node stripes = root["ledStripes"];
    if (stripes && stripes.IsSequence())
    {
      for (YAML::Node stripe : stripes)
      {
        const int board = Read<int>(stripe, "board", 0);
        const int port = Read<int>(stripe, "port", 0);

        YAML::Node lamps(YAML::NodeType::Sequence);
        for (const LedStringWalk::Pixel& pixel : pixels)
        {
          if (pixel.board != board || pixel.port != port)
          {
            continue;
          }
          char color[8];
          snprintf(color, sizeof(color), "%06X", pixel.color & 0xFFFFFFu);
          YAML::Node lamp;
          lamp["description"] = "LED " + std::to_string(pixel.ledNumber);
          lamp["number"] = pixel.testLamp;
          lamp["ledNumber"] = pixel.ledNumber;
          lamp["color"] = std::string(color);
          lamps.push_back(lamp);
        }
        if (lamps.size() == 0)
        {
          continue;
        }

        stripe["lamps"] = lamps;
        stripe["flashers"] = YAML::Node(YAML::NodeType::Map);
        stripe["gi"] = YAML::Node(YAML::NodeType::Map);
        stripe["segments"] = YAML::Node(YAML::NodeType::Map);
        stripe["effects"] = YAML::Node(YAML::NodeType::Map);
      }
    }

    YAML::Emitter out;
    out << root;
    std::ofstream file(targetPath, std::ios::trunc);
    file << out.c_str() << "\n";
    if (!file)
    {
      if (pError) *pError = "failed to write " + targetPath;
      return false;
    }
  }
  catch (const std::exception& ex)
  {
    if (pError) *pError = std::string("failed to write the LED string test configuration: ") + ex.what();
    return false;
  }
  return true;
}
