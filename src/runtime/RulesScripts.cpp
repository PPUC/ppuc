#include "runtime/RulesScripts.h"

#include <algorithm>
#include <system_error>

bool IsOperatingSystemMetadata(const std::filesystem::path& path)
{
  const std::string name = path.filename().string();
  return !name.empty() && name.front() == '.';
}

bool CollectRulesScripts(const std::string& path, std::vector<std::string>& scripts, std::string& error)
{
  scripts.clear();
  error.clear();

  if (path.empty())
  {
    error = "Rules path is empty";
    return false;
  }

  std::error_code ec;
  const std::filesystem::path rulesPath(path);
  if (std::filesystem::is_regular_file(rulesPath, ec))
  {
    scripts.push_back(rulesPath.string());
    return true;
  }

  if (std::filesystem::is_directory(rulesPath, ec))
  {
    for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(rulesPath, ec))
    {
      if (ec)
      {
        error = "Unable to read Lua rules directory";
        return false;
      }
      if (!entry.is_regular_file(ec))
      {
        ec.clear();
        continue;
      }
      const std::filesystem::path filePath = entry.path();
      if (IsOperatingSystemMetadata(filePath))
      {
        continue;
      }
      if (filePath.extension() == ".lua")
      {
        scripts.push_back(filePath.string());
      }
    }

    std::sort(scripts.begin(), scripts.end());
    if (scripts.empty())
    {
      error = "Lua rules directory contains no .lua files";
      return false;
    }
    return true;
  }

  error = "Rules path is not a file or directory";
  return false;
}

bool ResolveGameFilePath(const std::string& gameDir, const std::string& relative, std::string* absolute)
{
  const std::filesystem::path path(relative);
  bool inside = !gameDir.empty() && !path.empty() && path.is_relative() && !path.has_root_name();
  for (const std::filesystem::path& part : path)
  {
    inside = inside && part != "..";
  }
  if (!inside)
  {
    return false;
  }
  *absolute = (std::filesystem::path(gameDir) / path).string();
  return true;
}
