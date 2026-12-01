#pragma once

#include <functional>
#include <string>

#include "Adjustments.h"
#include "tools/ToolsPage.h"

// The Adjustments screen of the service tools: every adjustment, the
// machine's first, then the game's, then a way back to the defaults.
//
// One value is edited at a time, on a copy, and only stored on ENTER, so ESC
// leaves it as it was -- with four buttons and no keyboard, stepping through a
// value is easy to overshoot, and giving up has to cost nothing. "Restore all
// defaults" asks first, starting on No.
//
// Shared by ppuc-pinmame and plugin-ppuc. Not thread safe: OnKey and
// BuildPage on the thread that owns the machine's state (Adjustments itself is
// thread safe; what a change sets off, OnAdjustmentChanged, is not).
//
// Depends on nothing but the standard library and Adjustments.
namespace tools
{

class AdjustmentsTool
{
 public:
  // An adjustment the operator changed and that is stored: the host applies
  // it, writes state/adjustments.txt and tells the rules.
  using ChangedFn = std::function<void(const std::string& name)>;
  using LogFn = std::function<void(const std::string& message)>;

  AdjustmentsTool(Adjustments& adjustments, ChangedFn changed, LogFn log = {});

  // Opened from the menu: nothing half edited, the selection where it was.
  void Open();

  enum class Result
  {
    Stay,
    // ESC with nothing to cancel: back to the menu.
    Leave,
  };
  Result OnKey(Key key);

  Page BuildPage() const;

  bool IsEditing() const { return m_editing; }
  bool IsConfirming() const { return m_confirming; }
  int Selection() const { return m_selection; }

 private:
  int RowCount() const;
  // The adjustment the selection is on, or empty on the "restore" row.
  std::string SelectedName() const;
  void Step(int direction);
  void Keep();
  void RestoreDefaults();

  Adjustments& m_adjustments;
  ChangedFn m_changed;
  LogFn m_log;
  int m_selection = 0;
  bool m_editing = false;
  StateValue m_editValue;
  bool m_confirming = false;
  bool m_confirmYes = false;
};

}  // namespace tools
