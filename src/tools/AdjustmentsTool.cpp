#include "tools/AdjustmentsTool.h"

#include <algorithm>
#include <vector>

namespace tools
{

AdjustmentsTool::AdjustmentsTool(Adjustments& adjustments, ChangedFn changed, LogFn log)
    : m_adjustments(adjustments), m_changed(std::move(changed)), m_log(std::move(log))
{
}

void AdjustmentsTool::Open()
{
  m_editing = false;
  m_confirming = false;
  m_confirmYes = false;
  m_selection = std::clamp(m_selection, 0, RowCount() - 1);
}

int AdjustmentsTool::RowCount() const { return static_cast<int>(m_adjustments.List().size()) + 1; }

std::string AdjustmentsTool::SelectedName() const
{
  const std::vector<Adjustments::Entry> entries = m_adjustments.List();
  if (m_selection < 0 || m_selection >= static_cast<int>(entries.size()))
  {
    return {};
  }
  return entries[m_selection].definition.name;
}

void AdjustmentsTool::Step(int direction)
{
  const std::string name = SelectedName();
  if (name.empty())
  {
    return;
  }
  if (!m_editing)
  {
    m_editing = true;
    m_editValue = m_adjustments.Get(name);
  }
  m_editValue = m_adjustments.Stepped(name, m_editValue, direction);
}

void AdjustmentsTool::Keep()
{
  m_editing = false;
  const std::string name = SelectedName();
  if (name.empty())
  {
    return;
  }
  const StateValue before = m_adjustments.Get(name);
  std::string error;
  if (!m_adjustments.Set(name, m_editValue, nullptr, &error))
  {
    if (m_log)
    {
      m_log(error);
    }
  }
  else if (m_adjustments.Get(name) != before && m_changed)
  {
    m_changed(name);
  }
}

void AdjustmentsTool::RestoreDefaults()
{
  if (m_log)
  {
    m_log("every adjustment restored to its default from the tools menu");
  }
  for (const Adjustments::Entry& entry : m_adjustments.List())
  {
    if (entry.value != entry.definition.defaultValue)
    {
      m_adjustments.ResetToDefault(entry.definition.name);
      if (m_changed)
      {
        m_changed(entry.definition.name);
      }
    }
  }
}

AdjustmentsTool::Result AdjustmentsTool::OnKey(Key key)
{
  const int count = RowCount();
  m_selection = std::clamp(m_selection, 0, count - 1);

  if (m_confirming)
  {
    switch (key)
    {
      case Key::Up:
      case Key::Down:
        m_confirmYes = !m_confirmYes;
        break;
      case Key::Left:
      case Key::Right:
        m_confirmYes = key == Key::Right;
        break;
      case Key::Enter:
        if (m_confirmYes)
        {
          RestoreDefaults();
        }
        m_confirming = false;
        break;
      case Key::Escape:
        m_confirming = false;
        break;
    }
    return Result::Stay;
  }

  switch (key)
  {
    case Key::Escape:
      if (m_editing)
      {
        // Cancelled: the stored value never changed.
        m_editing = false;
        return Result::Stay;
      }
      return Result::Leave;

    case Key::Up:
    case Key::Down:
      if (m_editing)
      {
        // UP is more, as on every coin door.
        Step(key == Key::Up ? 1 : -1);
      }
      else
      {
        const int delta = key == Key::Up ? -1 : 1;
        m_selection = (m_selection + delta + count) % count;
      }
      return Result::Stay;

    case Key::Left:
    case Key::Right:
      Step(key == Key::Right ? 1 : -1);
      return Result::Stay;

    case Key::Enter:
      if (SelectedName().empty())
      {
        m_confirming = true;
        m_confirmYes = false;
      }
      else if (!m_editing)
      {
        m_editing = true;
        m_editValue = m_adjustments.Get(SelectedName());
      }
      else
      {
        Keep();
      }
      return Result::Stay;
  }
  return Result::Stay;
}

Page AdjustmentsTool::BuildPage() const
{
  Page page;
  if (m_confirming)
  {
    page.kind = Page::Kind::Confirm;
    page.title = "ARE YOU SURE?";
    page.question = "Restore every adjustment to its default?";
    page.consequence = "Everything set at the machine is undone.";
    page.yes = m_confirmYes;
    page.keys = "up/down chooses    ENTER confirms    ESC goes back";
    return page;
  }

  const std::vector<Adjustments::Entry> entries = m_adjustments.List();
  const int count = static_cast<int>(entries.size()) + 1;
  const int selection = std::clamp(m_selection, 0, count - 1);

  page.title = "ADJUSTMENTS";
  page.minWidth = 900.0f;
  page.selection = selection;
  page.rows.reserve(count);
  for (int i = 0; i < count - 1; ++i)
  {
    const Adjustments::Entry& entry = entries[i];
    PageRow row;
    row.label = entry.definition.group == "Game" ? "Game: " + entry.definition.label : entry.definition.label;
    if (i == selection && m_editing)
    {
      row.value = "< " + Adjustments::Display(entry.definition, m_editValue) + " >";
      row.tone = PageRow::Tone::Attention;
    }
    else
    {
      row.value = Adjustments::Display(entry.definition, entry.value);
      // A value somebody changed stands out from the defaults.
      if (entry.value != entry.definition.defaultValue)
      {
        row.tone = PageRow::Tone::Changed;
      }
    }
    page.rows.push_back(std::move(row));
  }
  page.rows.push_back({"Restore all defaults", "", PageRow::Tone::Plain});

  page.about = "Factory defaults for everything on this list";
  if (selection < count - 1)
  {
    const Adjustments::Entry& entry = entries[selection];
    page.about = entry.definition.about;
    if (entry.value != entry.definition.defaultValue)
    {
      page.about += (page.about.empty() ? "" : "  ") + std::string("Default: ") +
                    Adjustments::Display(entry.definition, entry.definition.defaultValue);
    }
  }
  page.keys =
      m_editing ? "up/down changes    ENTER keeps    ESC cancels" : "up/down move    ENTER changes    ESC goes back";
  return page;
}

}  // namespace tools
