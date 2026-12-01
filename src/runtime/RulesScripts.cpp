#include "runtime/RulesScripts.h"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cstdlib>
#include <set>
#include <system_error>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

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

// The folder of the binary this code is in: the ppuc executable, or the VPX
// plugin's library.
static std::filesystem::path ModuleDirectory()
{
#ifdef _WIN32
  HMODULE module = nullptr;
  if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         reinterpret_cast<LPCWSTR>(&ModuleDirectory), &module))
  {
    wchar_t path[MAX_PATH];
    const DWORD n = GetModuleFileNameW(module, path, MAX_PATH);
    if (n > 0 && n < MAX_PATH) return std::filesystem::path(path).parent_path();
  }
  return {};
#else
  Dl_info info;
  if (dladdr(reinterpret_cast<void*>(&ModuleDirectory), &info) != 0 && info.dli_fname != nullptr)
  {
    std::error_code ec;
    const std::filesystem::path path = std::filesystem::weakly_canonical(info.dli_fname, ec);
    return (ec ? std::filesystem::path(info.dli_fname) : path).parent_path();
  }
  return {};
#endif
}

static bool IsKit(const std::filesystem::path& dir)
{
  std::error_code ec;
  return !dir.empty() && std::filesystem::is_regular_file(dir / "0100-kit-core.lua", ec);
}

std::string FindLuaKit()
{
  std::vector<std::filesystem::path> candidates;
  if (const char* env = std::getenv("PPUC_KIT"); env != nullptr && *env != '\0')
  {
    candidates.emplace_back(env);
  }
  const std::filesystem::path module = ModuleDirectory();
  if (!module.empty())
  {
    candidates.push_back(module / "lua" / "kit");
    candidates.push_back(module.parent_path() / "share" / "ppuc" / "lua" / "kit");
  }
#ifdef PPUC_LUA_KIT_DIR
  candidates.emplace_back(PPUC_LUA_KIT_DIR);
#endif
  for (const std::filesystem::path& dir : candidates)
  {
    if (IsKit(dir)) return dir.string();
  }
  return {};
}

bool GameUsesLuaKit(const std::string& gameYaml, std::string& error)
{
  error.clear();
  std::error_code ec;
  if (gameYaml.empty() || !std::filesystem::is_regular_file(gameYaml, ec))
  {
    return false;
  }
  try
  {
    const YAML::Node root = YAML::LoadFile(gameYaml);
    const YAML::Node kit = root["kit"];
    return kit && kit.IsScalar() && kit.as<bool>();
  }
  catch (const std::exception& e)
  {
    error = gameYaml + ": " + e.what();
    return false;
  }
}

bool CollectGameScripts(const std::string& rulesPath, const std::string& gameYaml, std::vector<std::string>& scripts,
                        std::string& kitDir, std::string& error)
{
  kitDir.clear();
  if (!CollectRulesScripts(rulesPath, scripts, error))
  {
    return false;
  }
  const bool wantsKit = GameUsesLuaKit(gameYaml, error);
  if (!error.empty())
  {
    return false;
  }
  if (!wantsKit)
  {
    return true;
  }
  kitDir = FindLuaKit();
  if (kitDir.empty())
  {
    error = gameYaml + " asks for PPUC's game kit (kit: true), but none was found (PPUC_KIT, lua/kit beside ppuc)";
    return false;
  }
  std::vector<std::string> kit;
  if (!CollectRulesScripts(kitDir, kit, error))
  {
    error += ": " + kitDir;
    return false;
  }
  std::set<std::string> names;
  for (const std::string& file : kit) names.insert(std::filesystem::path(file).filename().string());
  for (const std::string& file : scripts)
  {
    if (names.count(std::filesystem::path(file).filename().string()) == 0) kit.push_back(file);
  }
  scripts.swap(kit);
  return true;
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
