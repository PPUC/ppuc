#include "tools/ToolsCanvas.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "UiStyle.h"

#ifdef PPUC_HAS_SDL3_TTF
#include "SDL3_ttf/SDL_ttf.h"
#endif

namespace tools
{

namespace
{
constexpr SDL_Color kWhite{235, 235, 235, 255};
constexpr SDL_Color kDim{140, 140, 150, 255};
constexpr SDL_Color kAmber{255, 200, 70, 255};
constexpr SDL_Color kChanged{120, 200, 255, 255};
}  // namespace

// ---- Fonts ------------------------------------------------------------------

bool ToolsFonts::Open()
{
#ifdef PPUC_HAS_SDL3_TTF
  if (large != nullptr)
  {
    return true;
  }
  if (!TTF_WasInit() && !TTF_Init())
  {
    return false;
  }
  const auto open = [this](float pt) -> TTF_Font*
  { return TTF_OpenFontIO(SDL_IOFromConstMem(data.data(), data.size()), true, pt); };
  for (const char* path : uistyle::kFontCandidates)
  {
    size_t size = 0;
    void* file = SDL_LoadFile(path, &size);
    if (file == nullptr)
    {
      continue;
    }
    data.assign(static_cast<const uint8_t*>(file), static_cast<const uint8_t*>(file) + size);
    SDL_free(file);
    large = open(uistyle::kFontLargePt);
    if (large != nullptr)
    {
      small = open(uistyle::kFontSmallPt);
      compact = open(uistyle::kFontCompactPt);
      return true;
    }
    data.clear();
  }
#endif
  return false;
}

void ToolsFonts::Close()
{
#ifdef PPUC_HAS_SDL3_TTF
  for (TTF_Font** font : {&large, &small, &compact})
  {
    if (*font != nullptr)
    {
      TTF_CloseFont(*font);
      *font = nullptr;
    }
  }
#endif
  data.clear();  // after the fonts that read it
}

// ---- Text -------------------------------------------------------------------

#ifdef PPUC_HAS_SDL3_TTF
void ToolsCanvas::TruncateToWidth(char* text, TTF_Font* font, int maxWidth)
{
  if (!font || !text || maxWidth <= 0)
  {
    return;
  }
  int w = 0;
  int h = 0;
  while (*text && TTF_GetStringSize(font, text, 0, &w, &h) && w > maxWidth)
  {
    text[strlen(text) - 1] = '\0';
  }
}

int ToolsCanvas::MeasureTextWidth(const char* text, TTF_Font* font)
{
  int w = 0;
  int h = 0;
  if (!font || !text || !*text || !TTF_GetStringSize(font, text, 0, &w, &h))
  {
    return 0;
  }
  return w;
}

void ToolsCanvas::TextLeft(const char* text, TTF_Font* font, int x, int y, SDL_Color colour) const
{
  if (!font || !text || !*text)
  {
    return;
  }
  SDL_Surface* surface = TTF_RenderText_Blended(font, text, 0, colour);
  if (!surface)
  {
    return;
  }
  SDL_Texture* texture = SDL_CreateTextureFromSurface(m_renderer, surface);
  const float w = static_cast<float>(surface->w);
  const float h = static_cast<float>(surface->h);
  SDL_DestroySurface(surface);
  if (!texture)
  {
    return;
  }
  const SDL_FRect dst{static_cast<float>(x), static_cast<float>(y), w, h};
  SDL_RenderTexture(m_renderer, texture, nullptr, &dst);
  SDL_DestroyTexture(texture);
}

void ToolsCanvas::Text(const char* text, TTF_Font* font, int centerX, int y, SDL_Color colour) const
{
  if (!font || !text || !*text)
  {
    return;
  }
  const int w = MeasureTextWidth(text, font);
  TextLeft(text, font, centerX - w / 2, y, colour);
}
#else
void ToolsCanvas::TruncateToWidth(char*, TTF_Font*, int) {}
int ToolsCanvas::MeasureTextWidth(const char*, TTF_Font*) { return 0; }
void ToolsCanvas::TextLeft(const char*, TTF_Font*, int, int, SDL_Color) const {}
void ToolsCanvas::Text(const char*, TTF_Font*, int, int, SDL_Color) const {}
#endif

// ---- Parts ------------------------------------------------------------------

SDL_FRect ToolsCanvas::Panel(int w, int h, int rows, const char* title, float minWidth, bool fullScreen) const
{
  // Sized from the parts rather than a round number: heading, one row per
  // item, then two lines of help. Guessing the height once put the help text
  // across the last item.
  float panelW = fullScreen ? kColumnWidth : 760.0f;
  if (minWidth > panelW)
  {
    panelW = minWidth;
  }
  // Never wider than the screen it is drawn on, whatever the text wants.
  const float maxPanelW = static_cast<float>(w) - 48.0f;
  if (panelW > maxPanelW)
  {
    panelW = maxPanelW;
  }
  const float panelH = static_cast<float>(kPanelTop + rows * kRowHeight + kPanelFooter);
  const SDL_FRect panel{(static_cast<float>(w) - panelW) / 2.0f, (static_cast<float>(h) - panelH) / 2.0f, panelW,
                        panelH};
  const SDL_FRect full{0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h)};

  SDL_SetRenderDrawBlendMode(m_renderer, SDL_BLENDMODE_BLEND);
  if (fullScreen)
  {
    // Nearly opaque: the game behind is only a hint that it still runs.
    SDL_SetRenderDrawColor(m_renderer, 24, 26, 34, 245);
    SDL_RenderFillRect(m_renderer, &full);
  }
  else
  {
    // Dimmed rather than cleared: whatever is behind stays faintly visible,
    // so it is obvious the machine is still running underneath.
    SDL_SetRenderDrawColor(m_renderer, 0, 0, 0, 200);
    SDL_RenderFillRect(m_renderer, &full);
    SDL_SetRenderDrawColor(m_renderer, 24, 26, 34, 255);
    SDL_RenderFillRect(m_renderer, &panel);
    SDL_SetRenderDrawColor(m_renderer, 90, 96, 120, 255);
    SDL_RenderRect(m_renderer, &panel);
  }
  SDL_SetRenderDrawBlendMode(m_renderer, SDL_BLENDMODE_NONE);

  Text(title, m_fonts.large, w / 2, static_cast<int>(panel.y) + 24, kWhite);
  return panel;
}

int ToolsCanvas::HelpLine(const SDL_FRect& panel, const std::string& text, int y, SDL_Color colour) const
{
  if (text.empty())
  {
    return 0;
  }
  const int maxWidth = static_cast<int>(panel.w) - 32;
  const int centre = static_cast<int>(panel.x + panel.w / 2.0f);
  const auto draw = [&](const std::string& line, int lineY)
  {
    std::vector<char> buffer(line.begin(), line.end());
    buffer.push_back('\0');
    TruncateToWidth(buffer.data(), m_fonts.small, maxWidth);
    Text(buffer.data(), m_fonts.small, centre, lineY, colour);
  };
  if (MeasureTextWidth(text.c_str(), m_fonts.small) <= maxWidth)
  {
    draw(text, y);
    return 1;
  }
  size_t split = std::string::npos;
  for (size_t i = 0; i < text.size(); ++i)
  {
    if (text[i] == ' ' &&
        (split == std::string::npos || std::abs(static_cast<long>(i) - static_cast<long>(text.size() / 2)) <
                                           std::abs(static_cast<long>(split) - static_cast<long>(text.size() / 2))))
    {
      split = i;
    }
  }
  if (split == std::string::npos)
  {
    draw(text, y);
    return 1;
  }
  draw(text.substr(0, split), y);
  draw(text.substr(split + 1), y + 32);
  return 2;
}

void ToolsCanvas::Help(const SDL_FRect& panel, int helpY, const std::string& about, const std::string& keys) const
{
  const int lines = HelpLine(panel, about, helpY, kDim);
  HelpLine(panel, keys, helpY + (lines == 2 ? 72 : 40), kDim);
}

int ToolsCanvas::RowsThatFit(int h) { return std::max(3, (h - 24 - kPanelTop - kPanelFooter) / kRowHeight); }

int ToolsCanvas::FirstRow(int selection, int count, int visible)
{
  if (count <= visible)
  {
    return 0;
  }
  return std::clamp(selection - visible / 2, 0, count - visible);
}

void ToolsCanvas::Row(const SDL_FRect& panel, int y, bool selected, const char* label, const char* value,
                      SDL_Color valueColour) const
{
  if (selected)
  {
    SDL_SetRenderDrawColor(m_renderer, 44, 48, 62, 255);
    const SDL_FRect row{panel.x + 16.0f, static_cast<float>(y) - 6.0f, panel.w - 32.0f, 44.0f};
    SDL_RenderFillRect(m_renderer, &row);
  }
  TextLeft(selected ? ">" : " ", m_fonts.small, static_cast<int>(panel.x) + 32, y, selected ? kAmber : kDim);
  // The value column: at least 280 pixels from the right, and a label never
  // runs into it -- "Game: Midnight trigger" was drawn on top of its value.
  const int valueX = static_cast<int>(panel.x + panel.w) - std::max(280, static_cast<int>(panel.w * 0.38f));
  const int labelX = static_cast<int>(panel.x) + 64;
  std::vector<char> shown(label, label + strlen(label) + 1);
  if (value != nullptr && value[0] != '\0')
  {
    TruncateToWidth(shown.data(), m_fonts.small, valueX - labelX - 24);
  }
  TextLeft(shown.data(), m_fonts.small, labelX, y, selected ? kWhite : kDim);
  if (value != nullptr && value[0] != '\0')
  {
    std::vector<char> shownValue(value, value + strlen(value) + 1);
    TruncateToWidth(shownValue.data(), m_fonts.small, static_cast<int>(panel.x + panel.w) - 24 - valueX);
    TextLeft(shownValue.data(), m_fonts.small, valueX, y, valueColour);
  }
}

// ---- Pages ------------------------------------------------------------------

void ToolsCanvas::Draw(const Page& page, int w, int h) const
{
  if (page.kind == Page::Kind::Confirm)
  {
    DrawConfirm(page, w, h);
  }
  else
  {
    DrawList(page, w, h);
  }
}

void ToolsCanvas::DrawList(const Page& page, int w, int h) const
{
  const int count = static_cast<int>(page.rows.size());
  const int selection = count == 0 ? -1 : std::clamp(page.selection, 0, count - 1);
  const int visible = std::min(count, RowsThatFit(h));
  const int first = FirstRow(selection, count, visible);
  const SDL_FRect panel = Panel(w, h, visible, page.title.c_str(), page.minWidth);

  for (int row = 0; row < visible; ++row)
  {
    const int i = first + row;
    const PageRow& item = page.rows[i];
    const bool selected = i == selection;
    SDL_Color colour = selected ? kWhite : kDim;
    if (item.tone == PageRow::Tone::Changed)
    {
      colour = kChanged;
    }
    else if (item.tone == PageRow::Tone::Attention)
    {
      colour = kAmber;
    }
    const int y = static_cast<int>(panel.y) + kPanelTop + row * kRowHeight;
    Row(panel, y, selected, item.label.c_str(), item.value.c_str(), colour);
  }

  const int helpY = static_cast<int>(panel.y) + kPanelTop + visible * kRowHeight + 12;
  Help(panel, helpY, page.about, page.keys);
}

void ToolsCanvas::DrawConfirm(const Page& page, int w, int h) const
{
  const SDL_FRect panel = Panel(w, h, 2, page.title.empty() ? "ARE YOU SURE?" : page.title.c_str());

  Text(page.question.c_str(), m_fonts.small, w / 2, static_cast<int>(panel.y) + 96, kWhite);
  Text(page.consequence.c_str(), m_fonts.small, w / 2, static_cast<int>(panel.y) + 136, kDim);

  // No on the left, and selected to begin with: the harmless answer is the
  // one a stray ENTER gives.
  const int y = static_cast<int>(panel.y) + kPanelTop + 2 * kRowHeight - 10;
  const char* options[2] = {"No", "Yes"};
  for (int i = 0; i < 2; ++i)
  {
    const bool selected = (i == 1) == page.yes;
    const int x = w / 2 + (i == 0 ? -160 : 40);
    if (selected)
    {
      SDL_SetRenderDrawColor(m_renderer, 58, 62, 80, 255);
      const SDL_FRect box{static_cast<float>(x) - 16.0f, static_cast<float>(y) - 6.0f, 136.0f, 44.0f};
      SDL_RenderFillRect(m_renderer, &box);
    }
    TextLeft(options[i], m_fonts.small, x, y, selected ? (i == 1 ? kAmber : kWhite) : kDim);
  }

  Text(page.keys.c_str(), m_fonts.small, w / 2, static_cast<int>(panel.y + panel.h) - 46, kDim);
}

// ---- The coin door notice ------------------------------------------------------

void ToolsCanvas::DrawNotice(const Notice& notice, const std::vector<std::string>& lines, int w, int h) const
{
  if (notice.kind == Notice::Kind::None || lines.empty() || w <= 0 || h <= 0)
  {
    return;
  }
  constexpr int kLargeLine = 72;
  constexpr int kSmallLine = 48;
  constexpr int kMargin = 40;
  const bool volume = notice.kind == Notice::Kind::Volume;
  const bool numericVolume =
      volume && lines.size() > 1 && !lines[1].empty() && lines[1].find_first_not_of("0123456789") == std::string::npos;

  // Which font each line takes: the headline and the second line large, the
  // hint small.
  auto fontOf = [&](size_t i) { return i < 2 ? m_fonts.large : m_fonts.small; };
  auto heightOf = [&](size_t i) { return i < 2 ? kLargeLine : kSmallLine; };
  int widest = 0;
  int height = 0;
  for (size_t i = 0; i < lines.size(); ++i)
  {
    widest = std::max(widest, MeasureTextWidth(lines[i].c_str(), fontOf(i)));
    height += heightOf(i);
  }
  constexpr int kBarHeight = 28;
  if (numericVolume)
  {
    widest = std::max(widest, 520);
    height += kBarHeight + 24;
  }
  float boxW = static_cast<float>(std::max(widest + 2 * kMargin, 640));
  boxW = std::min(boxW, static_cast<float>(w) - 24.0f);
  const float boxH = static_cast<float>(height + 2 * kMargin - 16);
  const SDL_FRect box{(static_cast<float>(w) - boxW) / 2.0f, (static_cast<float>(h) - boxH) / 2.0f, boxW, boxH};

  // A warning is red-framed, the volume framed as the tools are.
  const SDL_Color frame = volume ? SDL_Color{90, 96, 120, 255} : SDL_Color{220, 40, 40, 255};
  SDL_SetRenderDrawBlendMode(m_renderer, SDL_BLENDMODE_BLEND);
  SDL_SetRenderDrawColor(m_renderer, 16, 16, 22, 235);
  SDL_RenderFillRect(m_renderer, &box);
  SDL_SetRenderDrawColor(m_renderer, frame.r, frame.g, frame.b, 255);
  for (int i = 0; i < 4; ++i)
  {
    const SDL_FRect edge{box.x + i, box.y + i, box.w - 2 * i, box.h - 2 * i};
    SDL_RenderRect(m_renderer, &edge);
  }
  SDL_SetRenderDrawBlendMode(m_renderer, SDL_BLENDMODE_NONE);

  const int centre = w / 2;
  int y = static_cast<int>(box.y) + kMargin - 8;
  for (size_t i = 0; i < lines.size(); ++i)
  {
    SDL_Color colour = kWhite;
    if (i == 0 && !volume)
    {
      colour = notice.lit ? SDL_Color{255, 64, 56, 255} : SDL_Color{110, 36, 36, 255};
    }
    else if (i == 1)
    {
      colour = kAmber;
    }
    std::vector<char> buffer(lines[i].begin(), lines[i].end());
    buffer.push_back('\0');
    TruncateToWidth(buffer.data(), fontOf(i), static_cast<int>(box.w) - 2 * kMargin);
    Text(buffer.data(), fontOf(i), centre, y, colour);
    y += heightOf(i);
  }

  if (numericVolume)
  {
    // As a WPC's volume: a row of steps, lit up to the level.
    const int level = std::clamp(std::atoi(lines[1].c_str()), 0, 100);
    constexpr int kSteps = 20;
    const float barW = static_cast<float>(std::min(520, static_cast<int>(box.w) - 2 * kMargin));
    const float stepW = barW / kSteps;
    const float x0 = static_cast<float>(centre) - barW / 2.0f;
    for (int i = 0; i < kSteps; ++i)
    {
      const bool lit = (i + 1) * 100 <= level * kSteps + (kSteps / 2);
      if (lit)
        SDL_SetRenderDrawColor(m_renderer, kAmber.r, kAmber.g, kAmber.b, 255);
      else
        SDL_SetRenderDrawColor(m_renderer, 60, 62, 74, 255);
      const SDL_FRect step{x0 + i * stepW + 2.0f, static_cast<float>(y + 8), stepW - 4.0f,
                           static_cast<float>(kBarHeight)};
      SDL_RenderFillRect(m_renderer, &step);
    }
  }
}

}  // namespace tools
