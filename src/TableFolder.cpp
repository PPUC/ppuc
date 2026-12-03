#include "TableFolder.h"

#include <algorithm>
#include <fstream>
#include <map>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;

namespace tablefolder
{
namespace
{

constexpr const char* kSideLoadSuffix = ".ppuc.yaml";

bool EndsWith(const std::string& text, const std::string& suffix)
{
  return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::string Trim(const std::string& text)
{
  const size_t first = text.find_first_not_of(" \t\r\n");
  if (first == std::string::npos)
  {
    return {};
  }
  const size_t last = text.find_last_not_of(" \t\r\n");
  return text.substr(first, last - first + 1);
}

// The top-level `key: value` scalars of a YAML file: enough for the keys this
// needs, which are plain one-line scalars, quoted or not.
std::map<std::string, std::string> ReadTopLevelScalars(const fs::path& file)
{
  std::map<std::string, std::string> values;
  std::ifstream in(file);
  std::string line;
  while (std::getline(in, line))
  {
    if (line.empty() || line[0] == ' ' || line[0] == '\t' || line[0] == '#' || line[0] == '-')
    {
      continue;
    }
    const size_t colon = line.find(':');
    if (colon == std::string::npos)
    {
      continue;
    }
    const std::string key = Trim(line.substr(0, colon));
    std::string value = Trim(line.substr(colon + 1));
    if (!value.empty() && (value[0] == '"' || value[0] == '\''))
    {
      const size_t close = value.find(value[0], 1);
      value = close == std::string::npos ? value.substr(1) : value.substr(1, close - 1);
    }
    else
    {
      // A comment starts with " #".
      const size_t comment = value.find(" #");
      if (comment != std::string::npos)
      {
        value = Trim(value.substr(0, comment));
      }
    }
    values[key] = value;
  }
  return values;
}

bool IsFile(const fs::path& path)
{
  std::error_code ec;
  return fs::is_regular_file(path, ec);
}

bool IsDirectory(const fs::path& path)
{
  std::error_code ec;
  return fs::is_directory(path, ec);
}

}  // namespace

fs::path FindSideLoadFile(const fs::path& folder)
{
  std::vector<fs::path> candidates;
  std::error_code ec;
  for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
  {
    const std::string name = it->path().filename().string();
    if (name.empty() || name[0] == '.' || !EndsWith(name, kSideLoadSuffix) || !IsFile(it->path()))
    {
      continue;
    }
    candidates.push_back(it->path());
  }
  std::sort(candidates.begin(), candidates.end());
  for (const fs::path& candidate : candidates)
  {
    const std::string name = candidate.filename().string();
    const std::string stem = name.substr(0, name.size() - std::string(kSideLoadSuffix).size());
    if (IsFile(folder / (stem + ".vpx")))
    {
      return candidate;
    }
  }
  return candidates.empty() ? fs::path() : candidates.front();
}

namespace
{

bool IsGameFolder(const fs::path& folder) { return IsFile(folder / "io-boards.yaml"); }

// The entries of a folder with the given extension, by name.
std::vector<fs::path> FilesWithExtension(const fs::path& folder, const char* extension)
{
  std::vector<fs::path> found;
  std::error_code ec;
  for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
  {
    const std::string name = it->path().filename().string();
    if (!name.empty() && name[0] != '.' && it->path().extension() == extension && IsFile(it->path()))
    {
      found.push_back(it->path());
    }
  }
  std::sort(found.begin(), found.end());
  return found;
}

// The first game folder in <folder>/ppuc/ by name; empty when there is none.
fs::path FirstGameFolder(const fs::path& folder)
{
  std::vector<fs::path> games;
  std::error_code ec;
  for (fs::directory_iterator it(folder / "ppuc", ec), end; !ec && it != end; it.increment(ec))
  {
    const std::string name = it->path().filename().string();
    if (!name.empty() && name[0] != '.' && IsGameFolder(it->path()))
    {
      games.push_back(it->path());
    }
  }
  std::sort(games.begin(), games.end());
  return games.empty() ? fs::path() : games.front();
}

}  // namespace

bool IsTableFolder(const fs::path& folder)
{
  return IsDirectory(folder) && !IsFile(folder / "ppuc.ini") && !IsGameFolder(folder) &&
         !FirstGameFolder(folder).empty();
}

bool ReadTableFolder(const fs::path& folder, TableFolder* pTable, std::string* pError)
{
  auto fail = [&](const std::string& message)
  {
    if (pError != nullptr)
    {
      *pError = message;
    }
    return false;
  };

  TableFolder table;
  std::error_code ec;
  table.folder = fs::absolute(folder, ec).lexically_normal();
  if (ec)
  {
    table.folder = folder.lexically_normal();
  }
  if (table.folder.filename().empty())
  {
    table.folder = table.folder.parent_path();
  }

  table.sideLoad = FindSideLoadFile(table.folder);
  if (!table.sideLoad.empty())
  {
    const std::string name = table.sideLoad.filename().string();
    table.table = table.folder / (name.substr(0, name.size() - std::string(kSideLoadSuffix).size()) + ".vpx");

    const std::map<std::string, std::string> values = ReadTopLevelScalars(table.sideLoad);
    const auto value = [&](const char* key)
    {
      const auto it = values.find(key);
      return it == values.end() ? std::string() : it->second;
    };
    table.rom = value("rom");
    table.altsoundHardware = value("altsoundHardware");
    if (const std::string game = value("game"); !game.empty())
    {
      fs::path gameFolder(game);
      if (gameFolder.is_relative())
      {
        gameFolder = table.folder / gameFolder;
        // A bare name: one of the games in ppuc/.
        if (!IsDirectory(gameFolder) && fs::path(game).filename() == fs::path(game))
        {
          gameFolder = table.folder / "ppuc" / game;
        }
      }
      gameFolder = gameFolder.lexically_normal();
      if (gameFolder.filename().empty())
      {
        gameFolder = gameFolder.parent_path();
      }
      if (!IsGameFolder(gameFolder))
      {
        return fail(table.sideLoad.string() + ": the game folder " + gameFolder.string() +
                    " is not there (no io-boards.yaml)");
      }
      table.gameFolder = gameFolder;
    }
  }
  if (table.gameFolder.empty())
  {
    table.gameFolder = FirstGameFolder(table.folder);
    if (table.gameFolder.empty())
    {
      return fail(table.folder.string() + ": no game folder in ppuc/");
    }
  }
  if (table.table.empty())
  {
    const std::vector<fs::path> tables = FilesWithExtension(table.folder, ".vpx");
    if (!tables.empty())
    {
      table.table = tables.front();
    }
  }

  if (pTable != nullptr)
  {
    *pTable = std::move(table);
  }
  return true;
}

}  // namespace tablefolder
