#include "vpxplugin/SideLoad.h"

#include <yaml-cpp/yaml.h>

#include <exception>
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
    return true;
  }
  catch (const std::exception& ex)
  {
    *error = file + ": " + ex.what();
    return false;
  }
}
