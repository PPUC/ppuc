#include "PlayfieldMap.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <exception>
#include <filesystem>

namespace PlayfieldMap
{

std::vector<const Spot*> Map::Find(Kind kind, int number) const
{
  std::vector<const Spot*> found;
  for (const Spot& spot : spots)
  {
    if (spot.kind == kind && spot.number == number)
    {
      found.push_back(&spot);
    }
  }
  return found;
}

bool Map::Has(Kind kind) const
{
  return std::any_of(spots.begin(), spots.end(), [kind](const Spot& spot) { return spot.kind == kind; });
}

bool Load(const std::string& gameFolder, Map* pMap, std::string* pError)
{
  *pMap = Map();
  const std::filesystem::path folder = std::filesystem::path(gameFolder) / "playfield";
  const std::filesystem::path file = folder / "playfield.yaml";
  std::error_code ec;
  if (!std::filesystem::exists(file, ec))
  {
    return true;
  }
  try
  {
    const YAML::Node root = YAML::LoadFile(file.string());
    if (!root.IsMap())
    {
      if (pError)
      {
        *pError = file.string() + ": not a map";
      }
      return false;
    }
    const YAML::Node picture = root["picture"];
    if (picture && picture.IsScalar())
    {
      const std::string name = picture.as<std::string>();
      // A name beside the file, never a path out of the folder.
      if (!name.empty() && name.find('/') == std::string::npos && name.find('\\') == std::string::npos &&
          name != "." && name != ".." && std::filesystem::exists(folder / name, ec))
      {
        pMap->picture = (folder / name).string();
      }
    }
    const std::pair<const char*, Kind> lists[] = {
        {"switches", Kind::Switch}, {"lamps", Kind::Lamp}, {"flashers", Kind::Flasher}, {"coils", Kind::Coil}};
    for (const auto& [key, kind] : lists)
    {
      const YAML::Node items = root[key];
      if (!items || !items.IsSequence())
      {
        continue;
      }
      for (const YAML::Node& item : items)
      {
        if (!item.IsMap() || !item["number"] || !item["x"] || !item["y"])
        {
          continue;
        }
        Spot spot;
        spot.kind = kind;
        spot.number = item["number"].as<int>();
        spot.x = std::clamp(item["x"].as<float>(), 0.0f, 1.0f);
        spot.y = std::clamp(item["y"].as<float>(), 0.0f, 1.0f);
        if (item["description"] && item["description"].IsScalar())
        {
          spot.description = item["description"].as<std::string>();
        }
        pMap->spots.push_back(std::move(spot));
      }
    }
  }
  catch (const std::exception& e)
  {
    *pMap = Map();
    if (pError)
    {
      *pError = file.string() + ": " + e.what();
    }
    return false;
  }
  return true;
}

}  // namespace PlayfieldMap
