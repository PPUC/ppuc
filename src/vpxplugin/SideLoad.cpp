#include "vpxplugin/SideLoad.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <exception>
#include <sstream>
#include <stdexcept>
#include <filesystem>
#include <system_error>

#include "AltSoundCommand.h"

std::string SideLoadFileFor(const std::string& tablePath)
{
  if (tablePath.empty())
  {
    return {};
  }
  const std::filesystem::path table(tablePath);
  return (table.parent_path() / (table.stem().string() + ".ppuc.yaml")).string();
}

bool LoadSideLoad(const std::string& file, SideLoad* sideLoad, std::string* error)
{
  *sideLoad = SideLoad{};
  YAML::Node root;
  try
  {
    root = YAML::LoadFile(file);
  }
  catch (const std::exception& ex)
  {
    *error = "failed to parse " + file + ": " + ex.what();
    return false;
  }

  try
  {
    const YAML::Node game = root["game"];
    if (!game || !game.IsScalar() || game.as<std::string>().empty())
    {
      *error = file + ": `game:` must name the game folder";
      return false;
    }
    std::filesystem::path folder(game.as<std::string>());
    if (folder.is_relative())
    {
      folder = std::filesystem::path(file).parent_path() / folder;
    }
    std::error_code ec;
    const std::filesystem::path canonical = std::filesystem::weakly_canonical(folder, ec);
    if (!ec)
    {
      folder = canonical;
    }
    if (!std::filesystem::is_regular_file(folder / "game.yaml", ec))
    {
      *error = file + ": the game folder " + folder.string() + " has no game.yaml";
      return false;
    }

    sideLoad->file = file;
    sideLoad->gameFolder = folder.string();
    if (const YAML::Node rom = root["rom"]; rom && rom.IsScalar())
    {
      sideLoad->rom = rom.as<std::string>();
    }
    if (const YAML::Node hardware = root["altsoundHardware"]; hardware && hardware.IsScalar())
    {
      if (!AltSoundCommand::ParseHardware(hardware.as<std::string>(), &sideLoad->altsoundHardware))
      {
        *error =
            file + ": unknown altsoundHardware '" + hardware.as<std::string>() + "' (wpc95, wpcs, wpcdcs, s11c, ...)";
        *sideLoad = SideLoad{};
        return false;
      }
    }
    if (const YAML::Node buttons = root["coinDoorButtons"]; buttons && buttons.IsScalar())
    {
      std::string buttonsError;
      if (!CoinDoorButtons::Parse(buttons.as<std::string>(), &sideLoad->coinDoorButtons, &buttonsError))
      {
        *error = file + ": coinDoorButtons: " + buttonsError;
        *sideLoad = SideLoad{};
        return false;
      }
      sideLoad->hasCoinDoorButtons = true;
    }
    if (const YAML::Node door = root["coinDoorClosedSwitch"]; door && door.IsScalar())
    {
      const int number = door.as<int>();
      if (number < 0)
      {
        *error = file + ": coinDoorClosedSwitch must be a switch number, or 0 for none";
        *sideLoad = SideLoad{};
        return false;
      }
      sideLoad->coinDoorClosedSwitch = number;
    }
    if (const YAML::Node map = root["switchMap"]; map && map.IsScalar())
    {
      // "112:11, 114:12"
      std::string text = map.as<std::string>();
      std::replace(text.begin(), text.end(), ',', ' ');
      std::istringstream in(text);
      std::string pair;
      while (in >> pair)
      {
        const size_t colon = pair.find(':');
        int from = 0, to = 0;
        try
        {
          if (colon == std::string::npos) throw std::invalid_argument(pair);
          size_t used = 0;
          from = std::stoi(pair.substr(0, colon), &used);
          if (used != colon) throw std::invalid_argument(pair);
          const std::string rest = pair.substr(colon + 1);
          to = std::stoi(rest, &used);
          if (used != rest.size()) throw std::invalid_argument(pair);
        }
        catch (const std::exception&)
        {
          from = to = 0;
        }
        if (from <= 0 || to <= 0)
        {
          *error = file + ": switchMap: '" + pair + "' is not <table switch>:<game switch>";
          *sideLoad = SideLoad{};
          return false;
        }
        sideLoad->switchMap[from] = to;
      }
    }
    return true;
  }
  catch (const std::exception& ex)
  {
    *error = file + ": " + ex.what();
    return false;
  }
}
