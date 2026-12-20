#include "FirmwarePolicy.h"

#include <dirent.h>

#include <cstdio>

#include "Uf2Image.h"
#include "io-boards/PPUCProtocolV2.h"

namespace firmware
{

uint32_t OrdinalOf(const std::string& version)
{
  unsigned major = 0, minor = 0, patch = 0;
  char rest = 0;
  if (std::sscanf(version.c_str(), "%u.%u.%u%c", &major, &minor, &patch, &rest) != 3 || major > 255 || minor > 255 ||
      patch > 255)
  {
    return 0;
  }
  return (major << 16) | (minor << 8) | patch;
}

std::string VersionOf(uint32_t ordinal)
{
  return std::to_string((ordinal >> 16) & 0xFF) + "." + std::to_string((ordinal >> 8) & 0xFF) + "." +
         std::to_string(ordinal & 0xFF);
}

bool IsOutOfDate(const Board& board, const Image& image, bool allowDev, bool allowDowngrade)
{
  if (board.ordinal < image.ordinal)
  {
    return true;
  }
  // Going backwards is never automatic, but it has to be possible: bisecting
  // a regression, or undoing a bad release, otherwise means a USB cable and
  // the machine opened up. The image is verified against its announced CRC
  // before the bootloader is pointed at it either way, so an older image is
  // no more dangerous to install than a newer one - it is only a decision
  // nobody should make by accident.
  if (allowDowngrade && board.ordinal > image.ordinal)
  {
    return true;
  }
  if (!allowDev || board.ordinal != image.ordinal)
  {
    return false;
  }
  if (!image.hasBuildId || image.buildId == 0 || board.buildId == 0)
  {
    return false;
  }
  return board.buildId != image.buildId;
}

static Image FromParsedName(const uf2::FirmwareFileName& parsed, const std::string& path)
{
  Image image;
  if (!parsed.valid)
  {
    return image;
  }
  image.boardType = ppuc::v2::BoardTypeFromName(parsed.boardTypeName.c_str());
  if (image.boardType == ppuc::v2::kBoardTypeUnknown)
  {
    return image;
  }
  image.found = true;
  image.ordinal = parsed.versionOrdinal;
  image.version = parsed.version;
  image.hasBuildId = parsed.hasBuildId;
  image.buildId = parsed.buildId;
  image.path = path;
  return image;
}

Image FindNewestImage(const char* folder, uint8_t boardType)
{
  Image best;
  if (!folder)
  {
    return best;
  }
  DIR* dir = opendir(folder);
  if (!dir)
  {
    best.folderMissing = true;
    return best;
  }
  while (struct dirent* entry = readdir(dir))
  {
    const Image candidate =
        FromParsedName(uf2::ParseFirmwareFileName(entry->d_name), std::string(folder) + "/" + entry->d_name);
    if (!candidate.found || candidate.boardType != boardType)
    {
      continue;
    }
    const bool better = !best.found || candidate.ordinal > best.ordinal ||
                        (candidate.ordinal == best.ordinal && candidate.hasBuildId && !best.hasBuildId);
    if (better)
    {
      best = candidate;
    }
  }
  closedir(dir);
  return best;
}

Image ImageFromFile(const std::string& path)
{
  const size_t slash = path.find_last_of("/\\");
  const std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
  return FromParsedName(uf2::ParseFirmwareFileName(name), path);
}

const char* BlockedReason(uint8_t boardType, bool allowUnvalidated)
{
  if (allowUnvalidated || ppuc::v2::BoardTypeValidatedOnHardware(boardType))
  {
    return nullptr;
  }
  return "firmware for this board type has never been run on real hardware";
}

const char* DecisionName(Decision decision)
{
  switch (decision)
  {
    case Decision::Update:
      return "update";
    case Decision::NoAnswer:
      return "noAnswer";
    case Decision::NoImage:
      return "noImage";
    case Decision::OtherType:
      return "otherType";
    case Decision::UpToDate:
      return "upToDate";
    case Decision::OtherBuild:
      return "otherBuild";
    case Decision::BoardNewer:
      return "boardNewer";
    case Decision::NotValidated:
      return "notValidated";
  }
  return "?";
}

Decision Plan(const Board& board, const Image& image, const Rules& rules)
{
  if (!board.responded)
  {
    return Decision::NoAnswer;
  }
  if (!image.found)
  {
    return Decision::NoImage;
  }
  if (image.boardType != board.boardType)
  {
    return Decision::OtherType;
  }
  if (!IsOutOfDate(board, image, rules.allowDev, rules.allowDowngrade))
  {
    if (board.ordinal > image.ordinal)
    {
      return Decision::BoardNewer;
    }
    if (board.ordinal == image.ordinal && image.hasBuildId && image.buildId != 0 && board.buildId != 0 &&
        board.buildId != image.buildId)
    {
      return Decision::OtherBuild;
    }
    return Decision::UpToDate;
  }
  if (BlockedReason(board.boardType, rules.allowUnvalidated) != nullptr)
  {
    return Decision::NotValidated;
  }
  return Decision::Update;
}

}  // namespace firmware
