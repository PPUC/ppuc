#include "GamePackage.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <map>
#include <sstream>
#include <vector>

#include "miniz.h"

namespace fs = std::filesystem;

namespace gamepackage
{
namespace
{

// The record of what was unpacked, in the folder: "<crc32> <size> <path>" per
// line. Only what it lists is ever replaced or removed.
constexpr const char* kRecordName = ".ppuc-package";

struct Entry
{
  uint32_t crc = 0;
  uint64_t size = 0;
};

std::string Lower(std::string text)
{
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return text;
}

bool StartsWith(const std::string& text, const char* prefix) { return text.rfind(prefix, 0) == 0; }

// An entry name that stays inside the folder: relative, no "..", no drive
// letter, no backslash.
bool IsSafe(const std::string& name)
{
  if (name.empty() || name[0] == '/' || name.find('\\') != std::string::npos || name.find(':') != std::string::npos)
  {
    return false;
  }
  std::stringstream parts(name);
  std::string part;
  while (std::getline(parts, part, '/'))
  {
    if (part == "..")
    {
      return false;
    }
  }
  return true;
}

// The config tool's own data and what a Mac adds to a zip: not the game's.
bool IsGameFile(const std::string& name)
{
  if (StartsWith(name, "project/") || StartsWith(name, "team/") || StartsWith(name, "__MACOSX/"))
  {
    return false;
  }
  const std::string last = name.substr(name.rfind('/') == std::string::npos ? 0 : name.rfind('/') + 1);
  return last != ".DS_Store" && !StartsWith(last, "._");
}

// <Table>.ppuc.yaml: what makes a VPX table folder a game (TableFolder.h).
bool IsSideLoadName(const std::string& name)
{
  constexpr const char* kSuffix = ".ppuc.yaml";
  const size_t length = std::char_traits<char>::length(kSuffix);
  return name.size() > length && name.compare(name.size() - length, length, kSuffix) == 0 && name[0] != '.';
}

std::map<std::string, Entry> ReadRecord(const fs::path& folder)
{
  std::map<std::string, Entry> record;
  std::ifstream in(folder / kRecordName);
  std::string line;
  while (std::getline(in, line))
  {
    std::istringstream fields(line);
    Entry entry;
    std::string path;
    if (fields >> entry.crc >> entry.size && std::getline(fields >> std::ws, path) && !path.empty())
    {
      record[path] = entry;
    }
  }
  return record;
}

bool WriteRecord(const fs::path& folder, const std::map<std::string, Entry>& record)
{
  const fs::path temporary = folder / (std::string(kRecordName) + ".new");
  {
    std::ofstream out(temporary, std::ios::trunc);
    for (const auto& [path, entry] : record)
    {
      out << entry.crc << ' ' << entry.size << ' ' << path << '\n';
    }
    if (!out)
    {
      return false;
    }
  }
  std::error_code ec;
  fs::rename(temporary, folder / kRecordName, ec);
  return !ec;
}

// An entry name, which zip archives keep in UTF-8, as a path.
fs::path PathOf(const std::string& name) { return fs::path(std::u8string(name.begin(), name.end())); }

struct ZipCloser
{
  mz_zip_archive* zip;
  ~ZipCloser() { mz_zip_reader_end(zip); }
};

}  // namespace

bool IsGamePackage(const fs::path& path)
{
  std::error_code ec;
  const std::string extension = Lower(path.extension().string());
  return (extension == ".ppuc" || extension == ".zip") && fs::is_regular_file(path, ec);
}

fs::path UnpackedFolderOf(const fs::path& package)
{
  return package.parent_path() / ("." + package.filename().string() + ".game");
}

bool UnpackGamePackage(const fs::path& package, fs::path* pFolder, std::string* pError)
{
  auto fail = [&](const std::string& message)
  {
    if (pError != nullptr)
    {
      *pError = package.string() + ": " + message;
    }
    return false;
  };

  mz_zip_archive zip{};
  if (!mz_zip_reader_init_file(&zip, package.string().c_str(), 0))
  {
    return fail("not a zip archive");
  }
  ZipCloser closer{&zip};

  // What the package has: its game files, with their CRCs and sizes.
  std::map<std::string, std::pair<mz_uint, Entry>> files;
  std::vector<std::pair<std::string, std::pair<mz_uint, Entry>>> entries;
  const mz_uint count = mz_zip_reader_get_num_files(&zip);
  for (mz_uint i = 0; i < count; ++i)
  {
    mz_zip_archive_file_stat stat;
    if (!mz_zip_reader_file_stat(&zip, i, &stat) || stat.m_is_directory)
    {
      continue;
    }
    const std::string name = stat.m_filename;
    if (!IsSafe(name))
    {
      return fail("the entry " + name + " would leave the game folder");
    }
    if (IsGameFile(name))
    {
      entries.push_back({name, {i, Entry{stat.m_crc32, stat.m_uncomp_size}}});
    }
  }
  // A game folder (io-boards.yaml) or a VPX table folder (ppuc/<game>/ or a
  // <Table>.ppuc.yaml, TableFolder.h) at the top level, or inside one folder that holds all of it,
  // as zipping a folder by its name makes it.
  const auto isGameTop = [](const std::string& name)
  {
    if (name == "io-boards.yaml" || (name.find('/') == std::string::npos && IsSideLoadName(name)))
    {
      return true;
    }
    // ppuc/<game>/io-boards.yaml: a table folder's game.
    const size_t slash = name.find('/', 5);
    return StartsWith(name, "ppuc/") && slash != std::string::npos && slash > 5 &&
           name.compare(slash, std::string::npos, "/io-boards.yaml") == 0;
  };
  std::string root;
  if (std::none_of(entries.begin(), entries.end(), [&](const auto& entry) { return isGameTop(entry.first); }) &&
      !entries.empty() && entries.front().first.find('/') != std::string::npos)
  {
    const std::string candidate = entries.front().first.substr(0, entries.front().first.find('/') + 1);
    const bool allInside = std::all_of(entries.begin(), entries.end(),
                                       [&](const auto& entry) { return StartsWith(entry.first, candidate.c_str()); });
    const bool gameInside = std::any_of(entries.begin(), entries.end(), [&](const auto& entry)
                                        { return isGameTop(entry.first.substr(candidate.size())); });
    if (allInside && gameInside)
    {
      root = candidate;
    }
  }
  bool isGame = false;
  for (auto& [name, indexAndEntry] : entries)
  {
    const std::string relative = name.substr(root.size());
    if (relative.empty() || (!root.empty() && !IsGameFile(relative)))
    {
      continue;
    }
    isGame = isGame || isGameTop(relative);
    files[relative] = indexAndEntry;
  }
  if (!isGame)
  {
    return fail("no io-boards.yaml (nor ppuc/<game>/ of a table folder) at its top level: not a game");
  }

  const fs::path folder = UnpackedFolderOf(package);
  std::error_code ec;
  fs::create_directories(folder, ec);
  if (ec)
  {
    return fail("cannot create " + folder.string() + ": " + ec.message());
  }

  std::map<std::string, Entry> record = ReadRecord(folder);
  // Gone from the package: removed, if it was unpacked from it.
  for (auto it = record.begin(); it != record.end();)
  {
    if (files.find(it->first) == files.end())
    {
      fs::remove(folder / PathOf(it->first), ec);
      it = record.erase(it);
    }
    else
    {
      ++it;
    }
  }
  // New or changed: written through a temporary file, so that a power cut
  // never leaves half a file behind as if it were whole.
  for (const auto& [name, indexAndEntry] : files)
  {
    const auto& [index, entry] = indexAndEntry;
    const fs::path target = folder / PathOf(name);
    const auto known = record.find(name);
    if (known != record.end() && known->second.crc == entry.crc && known->second.size == entry.size &&
        fs::is_regular_file(target, ec) && fs::file_size(target, ec) == entry.size)
    {
      continue;
    }
    fs::create_directories(target.parent_path(), ec);
    fs::path temporary = target;
    temporary += ".unpacking";
    if (!mz_zip_reader_extract_to_file(&zip, index, temporary.string().c_str(), 0))
    {
      fs::remove(temporary, ec);
      return fail("cannot unpack " + name + " to " + folder.string());
    }
    fs::rename(temporary, target, ec);
    if (ec)
    {
      return fail("cannot write " + target.string() + ": " + ec.message());
    }
    record[name] = entry;
  }
  if (!WriteRecord(folder, record))
  {
    return fail("cannot write " + (folder / kRecordName).string());
  }
  if (pFolder != nullptr)
  {
    *pFolder = folder;
  }
  return true;
}

}  // namespace gamepackage
