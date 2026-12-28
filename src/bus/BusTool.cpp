// ppuc-bus: the IO boards on the bus without a game (docs/PPUC_BUS.md).
//
// Scans the addresses, reads the boards' counters and diagnostics, updates
// their firmware by the rules ppuc-pinmame follows (FirmwarePolicy), and, with
// a game folder, tries out switches, coils, lamps and LEDs. By hand it takes
// one command on the command line and prints text; with --json it reads one
// JSON command per line on stdin and answers with JSON lines on stdout, which
// is how the config tool drives it. libppuc's own log goes to stderr then.
//
// The bench is careful in this program, not only in a window that drives it:
// a coil is only ever pulsed, never longer than its maxPulseTime or
// kMaxPulseMs, one coil at a time, and everything is switched off when the
// bench closes, when stdin closes (the tool went away) and on exit.

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <poll.h>
#include <unistd.h>
#else
#include <io.h>
#endif

#include "BoardTypeCheck.h"
#include "FirmwarePolicy.h"
#include "PPUC.h"
#include "Uf2Image.h"
#include "io-boards/PPUCProtocolV2.h"
#include "ppuc_version.h"

// Last, so that its macros reach nothing but this file's own code.
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

namespace
{

using Clock = std::chrono::steady_clock;

// The longest pulse the bench gives any coil, whatever it is configured with,
// and the pulse of a coil without maxPulseTime.
constexpr int kMaxPulseMs = 100;
constexpr int kDefaultPulseMs = 30;
// The time between two pulses of one coil.
constexpr int kCoilRestMs = 500;
// How long to wait for a board to come back after an update.
constexpr int kBackWaitMs = 60000;

// The `firmware` folder a build (and the AppImage) puts beside ppuc-bus, as
// ppuc-pinmame's ResolveFirmwareDir finds it beside ppuc-pinmame. Empty when
// there is none. Never relative to the current directory: images are what
// boards get flashed with.
std::string FirmwareBesideExecutable()
{
  std::filesystem::path exe;
#if defined(_WIN32)
  wchar_t buffer[32768];
  const DWORD n = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(sizeof(buffer) / sizeof(buffer[0])));
  if (n > 0 && n < sizeof(buffer) / sizeof(buffer[0])) exe = std::filesystem::path(std::wstring(buffer, n));
#elif defined(__APPLE__)
  char buffer[4096];
  uint32_t size = sizeof(buffer);
  if (_NSGetExecutablePath(buffer, &size) == 0) exe = buffer;
#else
  std::error_code linkError;
  exe = std::filesystem::read_symlink("/proc/self/exe", linkError);
#endif
  if (exe.empty()) return "";
  std::error_code ec;
  const std::filesystem::path dir = exe.parent_path() / "firmware";
  return std::filesystem::is_directory(dir, ec) ? dir.string() : "";
}

// ---------------------------------------------------------------- output ---

std::string Escape(const std::string& text)
{
  std::string out;
  for (const char c : text)
  {
    switch (c)
    {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        if (static_cast<unsigned char>(c) < 0x20)
        {
          char buffer[8];
          snprintf(buffer, sizeof(buffer), "\\u%04x", c);
          out += buffer;
        }
        else
        {
          out += c;
        }
    }
  }
  return out;
}

// One JSON object, built in order.
class Obj
{
 public:
  explicit Obj(const char* event) { Raw("ev", "\"" + std::string(event) + "\""); }
  Obj& Str(const char* key, const std::string& value) { return Raw(key, "\"" + Escape(value) + "\""); }
  Obj& Int(const char* key, long long value) { return Raw(key, std::to_string(value)); }
  Obj& Bool(const char* key, bool value) { return Raw(key, value ? "true" : "false"); }
  Obj& Raw(const char* key, const std::string& json)
  {
    m_fields.push_back({key, json});
    return *this;
  }
  std::string Json() const
  {
    std::string out = "{";
    for (size_t i = 0; i < m_fields.size(); ++i)
    {
      out += (i ? ",\"" : "\"") + m_fields[i].first + "\":" + m_fields[i].second;
    }
    return out + "}";
  }
  std::string Text() const
  {
    std::string out;
    for (size_t i = 0; i < m_fields.size(); ++i)
    {
      std::string value = m_fields[i].second;
      if (value.size() >= 2 && value.front() == '"')
      {
        value = value.substr(1, value.size() - 2);
      }
      out += (i ? " " : "") + (i ? m_fields[i].first + "=" : "") + value;
    }
    return out;
  }

 private:
  std::vector<std::pair<std::string, std::string>> m_fields;
};

std::string Hex32(uint32_t value)
{
  char buffer[16];
  snprintf(buffer, sizeof(buffer), "%08x", value);
  return buffer;
}

// ------------------------------------------------------------------ tool ---

class BusTool
{
 public:
  BusTool(std::string port, bool json, FILE* out) : m_port(std::move(port)), m_json(json), m_out(out) {}
  ~BusTool() { Shutdown(); }

  bool Open()
  {
    m_ppuc = std::make_unique<PPUC>();
    m_ppuc->SetSerial(m_port.c_str());
    if (!m_ppuc->OpenBus())
    {
      m_ppuc.reset();
      return false;
    }
    return true;
  }

  void Emit(const Obj& obj)
  {
    std::lock_guard<std::mutex> lock(m_outMutex);
    fprintf(m_out, "%s\n", m_json ? obj.Json().c_str() : obj.Text().c_str());
    fflush(m_out);
  }

  // One command; false when it asks the program to end.
  bool Handle(const YAML::Node& command)
  {
    m_id = command["id"] ? command["id"].as<long long>(0) : 0;
    const std::string cmd = command["cmd"] ? command["cmd"].as<std::string>("") : "";
    try
    {
      if (cmd == "quit")
      {
        Done(cmd);
        return false;
      }
      bool ok = false;
      if (cmd == "scan")
        ok = Scan();
      else if (cmd == "stats")
        ok = Stats(command);
      else if (cmd == "diagnostics")
        ok = Diagnostics(command);
      else if (cmd == "plan")
        ok = Plan(command);
      else if (cmd == "update")
        ok = Update(command);
      else if (cmd == "bench")
        ok = Bench(command);
      else if (cmd == "coil")
        ok = Coil(command);
      else if (cmd == "lamp")
        ok = Lamp(command);
      else if (cmd == "lampColor")
        ok = LampColor(command);
      else if (cmd == "gi")
        ok = Gi(command);
      else if (cmd == "allOff")
        ok = AllOff();
      else if (cmd == "close")
        ok = CloseBench();
      else
        ok = Error("unknown command '" + cmd + "'");
      if (ok)
      {
        Done(cmd);
      }
    }
    catch (const std::exception& e)
    {
      Error(std::string("bad command: ") + e.what());
    }
    return true;
  }

  // Due coil offs and switch changes; called every few milliseconds.
  void Tick()
  {
    if (!m_bench)
    {
      return;
    }
    const auto now = Clock::now();
    if (m_coilOn != 0 && now >= m_coilOffAt)
    {
      m_ppuc->SetSolenoidState(m_coilOn, 0);
      Emit(Obj("coilOff").Int("number", m_coilOn));
      m_coilOn = 0;
    }
    while (PPUCSwitchState* change = m_ppuc->GetNextSwitchState())
    {
      Emit(Obj("switch").Int("number", change->number).Bool("closed", change->state != 0));
      delete change;  // taken off libppuc's queue, ours now
    }
  }

  int Errors() const { return m_errors; }

  void Shutdown()
  {
    if (!m_ppuc)
    {
      return;
    }
    if (m_bench)
    {
      AllOffNow();
      m_ppuc->Disconnect();
    }
    else
    {
      m_ppuc->CloseBus();
    }
    m_ppuc.reset();
    m_bench = false;
  }

 private:
  bool Error(const std::string& message)
  {
    ++m_errors;
    Emit(Obj("error").Int("id", m_id).Str("message", message));
    return false;
  }

  void Done(const std::string& cmd) { Emit(Obj("done").Int("id", m_id).Str("cmd", cmd)); }

  bool NeedAdmin()
  {
    if (m_bench)
    {
      return Error("the bench is running; close it first");
    }
    if (!m_ppuc && !Open())
    {
      return Error("cannot open " + m_port);
    }
    return true;
  }

  bool NeedBench()
  {
    if (!m_bench)
    {
      return Error("no bench: start one with a game folder");
    }
    return true;
  }

  static int Address(const YAML::Node& command)
  {
    if (!command["board"])
    {
      return -1;
    }
    const int board = command["board"].as<int>();
    if (board < 0 || board >= ppuc::v2::kMaxBoards)
    {
      throw std::runtime_error("board must be 0..7");
    }
    return board;
  }

  Obj BoardObj(const PPUCBoardVersion& v)
  {
    Obj obj("board");
    obj.Int("id", m_id).Int("board", v.board).Bool("responded", v.responded);
    if (!v.responded)
    {
      return obj;
    }
    const char* type = ppuc::v2::BoardTypeName(v.boardType);
    obj.Str("type", type ? type : "")
        .Str("firmware", v.FirmwareVersion())
        .Str("buildId", v.buildId ? Hex32(v.buildId) : "")
        .Int("capabilities", v.capabilities)
        .Str("adminProtocol", std::to_string(v.adminProtocolMajor) + "." + std::to_string(v.adminProtocolMinor))
        .Bool("validated", ppuc::v2::BoardTypeValidatedOnHardware(v.boardType));
    return obj;
  }

  bool Scan()
  {
    if (!NeedAdmin())
    {
      return false;
    }
    m_versions = m_ppuc->ScanBoards();
    for (const PPUCBoardVersion& v : m_versions)
    {
      Emit(BoardObj(v));
    }
    return true;
  }

  // The addresses a query asks: the one named, else those the last scan found.
  std::vector<uint8_t> Addresses(const YAML::Node& command)
  {
    const int one = Address(command);
    if (one >= 0)
    {
      return {static_cast<uint8_t>(one)};
    }
    if (m_versions.empty())
    {
      m_versions = m_ppuc->ScanBoards();
    }
    std::vector<uint8_t> boards;
    for (const PPUCBoardVersion& v : m_versions)
    {
      if (v.responded)
      {
        boards.push_back(v.board);
      }
    }
    return boards;
  }

  Obj StatsObj(const PPUCBoardStats& s)
  {
    Obj obj("stats");
    obj.Int("id", m_id).Int("board", s.board).Bool("responded", s.responded);
    if (!s.responded)
    {
      return obj;
    }
    obj.Int("rxFrames", s.rxFrames)
        .Int("rxCrcFail", s.rxCrcFail)
        .Int("txFrames", s.txFrames)
        .Int("selected", s.selected)
        .Int("versionQueries", s.versionQueries)
        .Int("versionReplies", s.versionReplies)
        .Bool("powerOn", (s.highPowerGate & 1) != 0)
        .Bool("coinDoorClosed", (s.highPowerGate & 2) != 0)
        .Int("resetCause", s.resetCause)
        .Str("lastStart", PPUC::ResetCauseName(s.resetCause));
    return obj;
  }

  bool Stats(const YAML::Node& command)
  {
    if (m_bench)
    {
      // While the poll loop runs: no flush, it is not under the port lock.
      for (const PPUCBoardStats& s : m_ppuc->QueryBoardStats(false))
      {
        Emit(StatsObj(s));
      }
      return true;
    }
    if (!NeedAdmin())
    {
      return false;
    }
    for (uint8_t board : Addresses(command))
    {
      Emit(StatsObj(m_ppuc->QueryBoardStatsAt(board)));
    }
    return true;
  }

  bool Diagnostics(const YAML::Node& command)
  {
    if (!NeedAdmin())
    {
      return false;
    }
    for (uint8_t board : Addresses(command))
    {
      const PPUCBoardDiagnostics d = m_ppuc->QueryBoardDiagnosticsAt(board);
      Obj obj("diagnostics");
      obj.Int("id", m_id).Int("board", d.board).Bool("responded", d.responded);
      if (d.responded)
      {
        std::string fields = "{";
        for (uint8_t i = 0; i < d.count && i < 16; ++i)
        {
          const char* name = PPUC::DiagnosticsFieldName(i);
          fields += (i ? ",\"" : "\"") + Escape(name ? name : std::to_string(i)) + "\":" + std::to_string(d.values[i]);
        }
        obj.Raw("fields", fields + "}");
      }
      Emit(obj);
    }
    return true;
  }

  static firmware::Rules RulesOf(const YAML::Node& command)
  {
    firmware::Rules rules;
    rules.allowDowngrade = command["allowDowngrade"] && command["allowDowngrade"].as<bool>();
    rules.allowDev = command["allowDev"] && command["allowDev"].as<bool>();
    rules.allowUnvalidated = command["allowUnvalidated"] && command["allowUnvalidated"].as<bool>();
    return rules;
  }

  // The folder images are taken from: the one asked for, else the firmware
  // folder beside ppuc-bus. Empty when there is neither.
  static std::string FirmwarePathOf(const YAML::Node& command)
  {
    if (command["firmwarePath"])
    {
      return command["firmwarePath"].as<std::string>();
    }
    return FirmwareBesideExecutable();
  }

  // The image for this board: the chosen file, or the newest of its type in
  // the folder. An empty, not found Image when neither is there.
  static firmware::Image ImageFor(const YAML::Node& command, uint8_t boardType)
  {
    if (command["image"])
    {
      return firmware::ImageFromFile(command["image"].as<std::string>());
    }
    const std::string folder = FirmwarePathOf(command);
    if (!folder.empty())
    {
      return firmware::FindNewestImage(folder.c_str(), boardType);
    }
    return {};
  }

  static firmware::Board BoardOf(const PPUCBoardVersion& v)
  {
    firmware::Board board;
    board.responded = v.responded;
    board.boardType = v.boardType;
    board.ordinal = v.FirmwareOrdinal();
    board.buildId = v.buildId;
    return board;
  }

  Obj PlanObj(const PPUCBoardVersion& v, const firmware::Image& image, firmware::Decision decision)
  {
    Obj obj("plan");
    obj.Int("id", m_id).Int("board", v.board).Str("decision", firmware::DecisionName(decision));
    if (v.responded)
    {
      obj.Str("from", v.FirmwareVersion()).Str("fromBuild", v.buildId ? Hex32(v.buildId) : "");
    }
    if (image.found)
    {
      obj.Str("to", image.version)
          .Str("toBuild", image.hasBuildId && image.buildId ? Hex32(image.buildId) : "")
          .Str("image", image.path);
    }
    return obj;
  }

  bool Plan(const YAML::Node& command)
  {
    if (!NeedAdmin())
    {
      return false;
    }
    if (!command["image"] && FirmwarePathOf(command).empty())
    {
      return Error("plan needs firmwarePath or image: there is no firmware folder beside ppuc-bus");
    }
    if (command["image"] && !firmware::ImageFromFile(command["image"].as<std::string>()).found)
    {
      return Error(
          "the file name does not say which board type and version the image is "
          "(<type>-<x.y.z>[+<build id>].uf2)");
    }
    m_versions = m_ppuc->ScanBoards();
    const firmware::Rules rules = RulesOf(command);
    for (const PPUCBoardVersion& v : m_versions)
    {
      if (!v.responded)
      {
        continue;
      }
      const firmware::Image image = ImageFor(command, v.boardType);
      Emit(PlanObj(v, image, firmware::Plan(BoardOf(v), image, rules)));
    }
    return true;
  }

  struct Progress
  {
    BusTool* tool;
    size_t lastPercent;
  };

  static void OnProgress(uint8_t board, size_t sent, size_t total, void* user)
  {
    Progress* progress = static_cast<Progress*>(user);
    const size_t percent = total ? sent * 100 / total : 100;
    if (percent == progress->lastPercent && sent != total)
    {
      return;
    }
    progress->lastPercent = percent;
    progress->tool->Emit(Obj("progress")
                             .Int("id", progress->tool->m_id)
                             .Int("board", board)
                             .Int("sent", static_cast<long long>(sent))
                             .Int("total", static_cast<long long>(total)));
  }

  bool Update(const YAML::Node& command)
  {
    if (!NeedAdmin())
    {
      return false;
    }
    const int board = Address(command);
    if (board < 0)
    {
      return Error("update needs a board");
    }
    // Asked again right before: the plan the caller saw may be old.
    const PPUCBoardVersion v = m_ppuc->QueryBoardVersionAt(static_cast<uint8_t>(board));
    const firmware::Image image = ImageFor(command, v.boardType);
    const firmware::Decision decision = firmware::Plan(BoardOf(v), image, RulesOf(command));
    Emit(PlanObj(v, image, decision));
    if (decision != firmware::Decision::Update)
    {
      return Error(std::string("board ") + std::to_string(board) +
                   " is not updated: " + firmware::DecisionName(decision));
    }
    const uf2::Uf2Image parsed = uf2::LoadUf2File(image.path);
    if (!parsed.valid)
    {
      return Error("the image is unusable: " + parsed.error);
    }
    if (parsed.familyId != 0 && parsed.familyId != uf2::kUf2FamilyRp2040)
    {
      return Error("the image is not for an RP2040");
    }

    Progress progress{this, 101};
    const PPUCFirmwareUpdateResult result = m_ppuc->UpdateBoardFirmware(
        static_cast<uint8_t>(board), image.boardType, parsed.data.data(), parsed.data.size(), OnProgress, &progress);
    Emit(Obj("updated")
             .Int("id", m_id)
             .Int("board", board)
             .Bool("ok", result.ok)
             .Int("status", result.status)
             .Int("sent", static_cast<long long>(result.bytesSent))
             .Str("error", result.error));
    m_versions.clear();
    if (!result.ok)
    {
      return Error("update of board " + std::to_string(board) + " failed: " + result.error);
    }

    // The board answers for a few seconds more, then reboots and copies the
    // image. Back is when it says it started for a firmware update, or when it
    // answers again after having been silent.
    const auto deadline = Clock::now() + std::chrono::milliseconds(kBackWaitMs);
    bool wasSilent = false;
    while (Clock::now() < deadline)
    {
      std::this_thread::sleep_for(std::chrono::milliseconds(300));
      const PPUCBoardStats stats = m_ppuc->QueryBoardStatsAt(static_cast<uint8_t>(board), 100);
      if (!stats.responded)
      {
        wasSilent = true;
        continue;
      }
      if (wasSilent || stats.resetCause == ppuc::v2::kResetCauseFirmwareUpdate)
      {
        const PPUCBoardVersion now = m_ppuc->QueryBoardVersionAt(static_cast<uint8_t>(board));
        Obj obj("back");
        obj.Int("id", m_id)
            .Int("board", board)
            .Str("firmware", now.responded ? now.FirmwareVersion() : "")
            .Str("buildId", now.buildId ? Hex32(now.buildId) : "")
            .Str("lastStart", PPUC::ResetCauseName(stats.resetCause));
        Emit(obj);
        return true;
      }
    }
    return Error("board " + std::to_string(board) + " did not come back within 60 s");
  }

  // -------------------------------------------------------------- bench ---

  bool Bench(const YAML::Node& command)
  {
    if (m_bench)
    {
      return Error("the bench is already running");
    }
    if (!command["gameFolder"])
    {
      return Error("bench needs gameFolder");
    }
    const std::string config = command["gameFolder"].as<std::string>() + "/io-boards.yaml";
    YAML::Node yaml;
    try
    {
      yaml = YAML::LoadFile(config);
    }
    catch (const std::exception& e)
    {
      return Error("cannot read " + config + ": " + e.what());
    }
    m_maxPulse.clear();
    if (yaml["pwmOutput"])
    {
      for (const YAML::Node& output : yaml["pwmOutput"])
      {
        // A GI string's output: its number is the string's.
        if (output["number"] && output["type"].as<std::string>("") != "gi")
        {
          m_maxPulse[output["number"].as<int>()] = output["maxPulseTime"] ? output["maxPulseTime"].as<int>(0) : 0;
        }
      }
    }

    // The admin bus gives way to the session.
    if (m_ppuc)
    {
      m_ppuc->CloseBus();
    }
    m_ppuc = std::make_unique<PPUC>();
    try
    {
      m_ppuc->LoadConfiguration(config.c_str());
    }
    catch (const std::exception& e)
    {
      m_ppuc.reset();
      return Error(std::string("the configuration is refused: ") + e.what());
    }
    m_ppuc->SetSerial(m_port.c_str());
    std::string mismatch;
    PPUC* ppuc = m_ppuc.get();
    m_ppuc->SetBeforeConfigurationHook(
        [ppuc, &mismatch]() -> bool
        {
          for (const PPUCBoardVersion& v : ppuc->QueryBoardVersions(2000))
          {
            if (!v.responded)
            {
              continue;
            }
            const uint8_t configured = ppuc->GetConfiguredBoardType(v.board);
            if (boardtype::Compare(configured, v.boardType) == boardtype::Verdict::Mismatch)
            {
              const char* c = ppuc::v2::BoardTypeName(configured);
              const char* r = ppuc::v2::BoardTypeName(v.boardType);
              mismatch += "board " + std::to_string(v.board) + " is configured as " + (c ? c : "?") + " but is " +
                          (r ? r : "?") + ". ";
            }
          }
          return mismatch.empty();
        });
    if (!m_ppuc->Connect())
    {
      m_ppuc->Disconnect();
      m_ppuc.reset();
      return Error(mismatch.empty() ? "the boards could not be configured (see the log)" : mismatch);
    }
    m_ppuc->StartUpdates();
    m_bench = true;
    m_coilOn = 0;
    m_lastPulse.clear();
    // High power on, as ppuc-pinmame's coil test does; the boards' own gate
    // (coin door, game-on) still decides.
    if (m_ppuc->GetGameOnSolenoid() != 0)
    {
      m_ppuc->SetSolenoidState(m_ppuc->GetGameOnSolenoid(), 1);
    }

    // A flipper the boards drive takes no coil command, so its test would do
    // nothing: with its fast-flip off it is a coil like any other. Its button
    // is an input here; no game runs that would enable it.
    for (const PPUCCoil& coil : m_ppuc->GetCoils())
    {
      if (m_ppuc->IsBoardFlipperCoil(coil.number))
      {
        m_ppuc->SetFastFlipEnabled(coil.number, false);
      }
    }

    std::string coils = "[";
    for (const PPUCCoil& coil : m_ppuc->GetCoils())
    {
      coils += (coils.size() > 1 ? "," : "") + Obj("coil")
                                                   .Int("number", coil.number)
                                                   .Int("board", coil.board)
                                                   .Int("port", coil.port)
                                                   .Str("description", coil.description)
                                                   .Int("pulseMs", PulseLimit(coil.number))
                                                   .Json();
    }
    std::string switches = "[";
    for (const PPUCSwitch& s : m_ppuc->GetSwitches())
    {
      switches += (switches.size() > 1 ? "," : "") + Obj("switch")
                                                         .Int("number", s.number)
                                                         .Int("board", s.board)
                                                         .Int("port", s.port)
                                                         .Str("description", s.description)
                                                         .Bool("closed", m_ppuc->IsSwitchClosed(s.number))
                                                         .Json();
    }
    std::string lamps = "[";
    for (const PPUCLamp& lamp : m_ppuc->GetLamps())
    {
      lamps += (lamps.size() > 1 ? "," : "") + Obj("lamp")
                                                   .Int("number", lamp.number)
                                                   .Int("board", lamp.board)
                                                   .Int("port", lamp.port)
                                                   .Str("description", lamp.description)
                                                   .Json();
    }
    Emit(Obj("bench")
             .Int("id", m_id)
             .Raw("coils", coils + "]")
             .Raw("switches", switches + "]")
             .Raw("lamps", lamps + "]")
             .Int("maxPulseMs", kMaxPulseMs));
    // What the boards reported while they were configured is history.
    while (m_ppuc->GetNextSwitchState() != nullptr)
    {
    }
    return true;
  }

  int PulseLimit(int number) const
  {
    const auto it = m_maxPulse.find(number);
    const int configured = it == m_maxPulse.end() ? 0 : it->second;
    return configured > 0 ? std::min(configured, kMaxPulseMs) : kDefaultPulseMs;
  }

  bool Coil(const YAML::Node& command)
  {
    if (!NeedBench())
    {
      return false;
    }
    const int number = command["number"].as<int>();
    bool known = false;
    for (const PPUCCoil& coil : m_ppuc->GetCoils())
    {
      known = known || coil.number == number;
    }
    if (!known)
    {
      return Error("coil " + std::to_string(number) + " is not configured");
    }
    if (number == m_ppuc->GetGameOnSolenoid())
    {
      return Error("the game-on relay is the bench's own");
    }
    if (m_coilOn != 0)
    {
      return Error("coil " + std::to_string(m_coilOn) + " is still on; one coil at a time");
    }
    const auto now = Clock::now();
    const auto last = m_lastPulse.find(number);
    if (last != m_lastPulse.end() && now - last->second < std::chrono::milliseconds(kCoilRestMs))
    {
      return Error("coil " + std::to_string(number) + " rests for " + std::to_string(kCoilRestMs) +
                   " ms between pulses");
    }
    const int limit = PulseLimit(number);
    const int requested = command["pulseMs"] ? command["pulseMs"].as<int>() : limit;
    const int pulse = std::max(1, std::min(requested, limit));
    m_ppuc->SetSolenoidState(number, 1);
    m_coilOn = number;
    m_coilOffAt = now + std::chrono::milliseconds(pulse);
    m_lastPulse[number] = now;
    Emit(Obj("coil").Int("id", m_id).Int("number", number).Int("pulseMs", pulse).Bool("limited", pulse < requested));
    return true;
  }

  bool Lamp(const YAML::Node& command)
  {
    if (!NeedBench())
    {
      return false;
    }
    m_ppuc->SetLampState(command["number"].as<int>(), command["on"].as<bool>() ? 1 : 0);
    return true;
  }

  bool LampColor(const YAML::Node& command)
  {
    if (!NeedBench())
    {
      return false;
    }
    const int number = command["number"].as<int>();
    bool ok = false;
    if (command["rgb"])
    {
      ok = m_ppuc->SetLampColor(number,
                                static_cast<uint32_t>(std::stoul(command["rgb"].as<std::string>(), nullptr, 16)));
    }
    else
    {
      ok = m_ppuc->ResetLampColor(number);
    }
    return ok ? true : Error("lamp " + std::to_string(number) + " takes no colour (no LED of its own, or firmware before 0.5.11)");
  }

  bool Gi(const YAML::Node& command)
  {
    if (!NeedBench())
    {
      return false;
    }
    const int string = command["string"].as<int>();
    if (command["level"])
    {
      m_ppuc->SetGIState(string, std::max(0, std::min(8, command["level"].as<int>())));
    }
    if (command["rgb"])
    {
      const uint32_t rgb = static_cast<uint32_t>(std::stoul(command["rgb"].as<std::string>(), nullptr, 16));
      if (!m_ppuc->SetGiColorProgram(string, {rgb}, PPUC::GiEffectFromName("static"), 0))
      {
        return Error("GI string " + std::to_string(string) + " takes no colour");
      }
    }
    return true;
  }

  void AllOffNow()
  {
    for (const PPUCCoil& coil : m_ppuc->GetCoils())
    {
      m_ppuc->SetSolenoidState(coil.number, 0);
    }
    for (const PPUCLamp& lamp : m_ppuc->GetLamps())
    {
      m_ppuc->SetLampState(lamp.number, 0);
    }
    if (m_coilOn != 0)
    {
      Emit(Obj("coilOff").Int("number", m_coilOn));
    }
    m_coilOn = 0;
  }

  bool AllOff()
  {
    if (!NeedBench())
    {
      return false;
    }
    AllOffNow();
    return true;
  }

  bool CloseBench()
  {
    if (!m_bench)
    {
      return true;
    }
    AllOffNow();
    m_ppuc->Disconnect();
    m_ppuc.reset();
    m_bench = false;
    return true;
  }

  std::string m_port;
  bool m_json;
  FILE* m_out;
  std::mutex m_outMutex;
  std::unique_ptr<PPUC> m_ppuc;
  long long m_id = 0;
  int m_errors = 0;
  std::vector<PPUCBoardVersion> m_versions;
  bool m_bench = false;
  std::map<int, int> m_maxPulse;
  int m_coilOn = 0;
  Clock::time_point m_coilOffAt;
  std::map<int, Clock::time_point> m_lastPulse;
};

// ------------------------------------------------------------------ input ---

// Lines from stdin without blocking the loop that times the coils: poll()
// with a timeout, then whatever is there.
class LineReader
{
 public:
  // A line within timeoutMs; false with eof set when stdin closed.
  bool Next(std::string& line, int timeoutMs, bool& eof)
  {
    eof = false;
    if (TakeLine(line))
    {
      return true;
    }
    if (m_eof)
    {
      eof = true;
      return false;
    }
#ifndef _WIN32
    pollfd fd{STDIN_FILENO, POLLIN, 0};
    if (poll(&fd, 1, timeoutMs) > 0)
    {
      char buffer[4096];
      const ssize_t n = read(STDIN_FILENO, buffer, sizeof(buffer));
      if (n <= 0)
      {
        m_eof = true;
      }
      else
      {
        m_pending.append(buffer, static_cast<size_t>(n));
      }
    }
#else
    // Windows: a blocking line, the bench's timing then waits for input.
    std::string text;
    if (std::getline(std::cin, text))
    {
      m_pending += text + "\n";
    }
    else
    {
      m_eof = true;
    }
#endif
    if (TakeLine(line))
    {
      return true;
    }
    eof = m_eof;
    return false;
  }

 private:
  bool TakeLine(std::string& line)
  {
    const size_t end = m_pending.find('\n');
    if (end == std::string::npos)
    {
      return false;
    }
    line = m_pending.substr(0, end);
    m_pending.erase(0, end + 1);
    return true;
  }

  std::string m_pending;
  bool m_eof = false;
};

std::atomic<bool> g_stop{false};

void OnSignal(int) { g_stop = true; }

void Usage()
{
  fprintf(stderr,
          "usage: ppuc-bus -s <serial port | sim:<socket>> --json\n"
          "       ppuc-bus -s <port> scan | stats | diagnostics [--board N]\n"
          "       ppuc-bus -s <port> plan [--firmware-path DIR | --image FILE.uf2] [allow flags]\n"
          "       ppuc-bus -s <port> update --board N [--firmware-path DIR | --image FILE.uf2] [allow flags]\n"
          "  --firmware-path defaults to the firmware folder beside ppuc-bus.\n"
          "  allow flags: --allow-firmware-downgrade --allow-dev-firmware-update\n"
          "               --allow-unvalidated-firmware-update\n"
          "  --json reads one JSON command per line on stdin (docs/PPUC_BUS.md).\n");
}

}  // namespace

int main(int argc, char** argv)
{
  std::string port;
  bool json = false;
  YAML::Node command(YAML::NodeType::Map);
  for (int i = 1; i < argc; ++i)
  {
    const std::string arg = argv[i];
    const bool hasValue = i + 1 < argc;
    if ((arg == "-s" || arg == "--serial") && hasValue)
      port = argv[++i];
    else if (arg == "--json")
      json = true;
    else if (arg == "--board" && hasValue)
      command["board"] = std::atoi(argv[++i]);
    else if (arg == "--firmware-path" && hasValue)
      command["firmwarePath"] = argv[++i];
    else if (arg == "--image" && hasValue)
      command["image"] = argv[++i];
    else if (arg == "--allow-firmware-downgrade")
      command["allowDowngrade"] = true;
    else if (arg == "--allow-dev-firmware-update")
      command["allowDev"] = true;
    else if (arg == "--allow-unvalidated-firmware-update")
      command["allowUnvalidated"] = true;
    else if (arg == "--version")
    {
      printf("ppuc-bus %s, libppuc %s\n", PPUC_EXECUTABLE_VERSION, PPUC::GetLibraryVersion());
      return 0;
    }
    else if (arg == "-h" || arg == "--help")
    {
      Usage();
      return 0;
    }
    else if (!arg.empty() && arg[0] != '-' && !command["cmd"])
      command["cmd"] = arg;
    else
    {
      Usage();
      return 2;
    }
  }
  if (port.empty() || (!json && !command["cmd"]))
  {
    Usage();
    return 2;
  }

  // With --json, stdout is the answer stream: what libppuc prints goes to
  // stderr, and the answers to a copy of the original stdout.
  FILE* out = stdout;
  if (json)
  {
#ifndef _WIN32
    const int answers = dup(STDOUT_FILENO);
    dup2(STDERR_FILENO, STDOUT_FILENO);
    out = fdopen(answers, "w");
#else
    const int answers = _dup(1);
    _dup2(2, 1);
    out = _fdopen(answers, "w");
#endif
  }
  std::signal(SIGINT, OnSignal);
  std::signal(SIGTERM, OnSignal);

  BusTool tool(port, json, out);
  if (!tool.Open())
  {
    tool.Emit(Obj("error").Str("message", "cannot open " + port));
    return 1;
  }
  if (!json)
  {
    // One command and its answer; an error ends with status 1.
    tool.Handle(command);
    tool.Shutdown();
    return tool.Errors() > 0 ? 1 : 0;
  }

  tool.Emit(
      Obj("ready").Str("version", PPUC_EXECUTABLE_VERSION).Str("libppuc", PPUC::GetLibraryVersion()).Str("port", port));
  LineReader reader;
  while (!g_stop)
  {
    std::string line;
    bool eof = false;
    if (reader.Next(line, 5, eof))
    {
      if (line.find_first_not_of(" \t\r") == std::string::npos)
      {
        continue;
      }
      YAML::Node parsed;
      try
      {
        parsed = YAML::Load(line);
      }
      catch (const std::exception& e)
      {
        tool.Emit(Obj("error").Str("message", std::string("not JSON: ") + e.what()));
        continue;
      }
      if (!parsed.IsMap())
      {
        tool.Emit(Obj("error").Str("message", "a command is a JSON object"));
        continue;
      }
      if (!tool.Handle(parsed))
      {
        break;
      }
    }
    if (eof)
    {
      break;
    }
    tool.Tick();
  }
  tool.Shutdown();
  if (out != stdout)
  {
    fclose(out);
  }
  return 0;
}
