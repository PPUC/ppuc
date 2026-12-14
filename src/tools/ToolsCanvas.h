#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "SDL3/SDL.h"
#include "tools/ServiceNotice.h"
#include "tools/ToolsPage.h"

struct TTF_Font;

// How the service tools are drawn: text, the panel with its heading, rows,
// help lines, a yes/no question -- and a whole tools::Page from those. Into any
// SDL renderer: ppuc-pinmame's backbox window, or the software renderer
// plugin-ppuc paints the scoreboard with for VPX.
//
// Geometry is for a 1080-line screen, as UiStyle.h's font sizes are; a shorter
// screen gets fewer rows (RowsThatFit) and a list that scrolls.
//
// Without SDL_ttf (PPUC_HAS_SDL3_TTF not defined) the text draws nothing and
// measures 0; the panels and the selection bar are still drawn.
namespace tools
{

struct ToolsFonts
{
  TTF_Font* large = nullptr;
  TTF_Font* small = nullptr;
  // For lists that would not fit at the small size.
  TTF_Font* compact = nullptr;

  // The first of UiStyle.h's candidates that opens, at its three sizes. Needs
  // TTF_Init. False when none does: the tools then draw without text.
  bool Open();
  void Close();

  // The font file, read once; the three sizes read it from here, not through
  // the file (see Scoreboard.cpp's LoadTexture for why).
  std::vector<uint8_t> data;
};

class ToolsCanvas
{
 public:
  // Panel geometry, shared by every tool so they line up with each other.
  static constexpr int kPanelTop = 104;  // heading, down to the first row
  static constexpr int kRowHeight = 52;
  static constexpr int kPanelFooter = 116;  // two lines of help below the rows
  // The column the tools' rows are laid out in, on a screen of any width.
  static constexpr float kColumnWidth = 1100.0f;

  ToolsCanvas(SDL_Renderer* renderer, const ToolsFonts& fonts) : m_renderer(renderer), m_fonts(fonts) {}

  SDL_Renderer* Renderer() const { return m_renderer; }
  const ToolsFonts& Fonts() const { return m_fonts; }

  // ---- Text ---------------------------------------------------------------
  // Centred on `centerX`, or from `x`. `y` is the top of the line.
  void Text(const char* text, TTF_Font* font, int centerX, int y, SDL_Color colour) const;
  void TextLeft(const char* text, TTF_Font* font, int x, int y, SDL_Color colour) const;
  // Shortens text in place until it fits, measuring it rather than guessing at
  // a character width: names are proportional and an estimate that is wrong by
  // 20% either wastes half a column or runs into the next one.
  static void TruncateToWidth(char* text, TTF_Font* font, int maxWidth);
  static int MeasureTextWidth(const char* text, TTF_Font* font);

  // ---- The parts of a tool's screen ----------------------------------------
  // The screen behind a tool and the column its rows go in, with the heading.
  //
  // The tools take the whole screen: a box in the middle left long setting
  // names and their help running out over its edge, and on a backbox screen
  // there is room to spare. Their rows sit in a column of kColumnWidth in the
  // middle, so the label and its value stay close together on a wide screen.
  // fullScreen false is the old box, for what is shown over a game rather than
  // instead of it: the music chooser and the health notice. minWidth widens
  // that box for content that does not fit it.
  SDL_FRect Panel(int w, int h, int rows, const char* title, float minWidth = 0.0f, bool fullScreen = true) const;
  // One row of a list: the marker, the label, and an optional value on the
  // right.
  void Row(const SDL_FRect& panel, int y, bool selected, const char* label, const char* value,
           SDL_Color valueColour) const;
  // A line of help under a tool's rows, centred in its column. A line wider
  // than the column is split at the space nearest its middle into two, and a
  // half still too wide is cut short. Returns the lines drawn.
  int HelpLine(const SDL_FRect& panel, const std::string& text, int y, SDL_Color colour) const;
  // The two lines under a tool's rows: what the selected row is about, then
  // the buttons. The buttons move down when the first line needed two.
  void Help(const SDL_FRect& panel, int helpY, const std::string& about, const std::string& keys) const;

  // How many rows of a list fit on a screen `h` high. A backbox screen can be
  // 480 lines; the panel's heading and help take their share first.
  static int RowsThatFit(int h);
  // The first row to draw so that `selection` stays in a window of `visible`
  // rows, scrolled as little as possible around the middle.
  static int FirstRow(int selection, int count, int visible);

  // ---- Whole pages ----------------------------------------------------------
  // A list, scrolled to its selection, or a yes/no question.
  void Draw(const Page& page, int w, int h) const;

  // PPUC's coin door, high power or volume notice (ServiceNotice.h), as a
  // box in the middle of what is drawn already: the game stays visible
  // around it. `lines` are the notice's lines as they are to be shown, that
  // is translated. The headline blinks; a volume gets a bar under its level.
  void DrawNotice(const Notice& notice, const std::vector<std::string>& lines, int w, int h) const;

 private:
  void DrawList(const Page& page, int w, int h) const;
  void DrawConfirm(const Page& page, int w, int h) const;

  SDL_Renderer* m_renderer;
  ToolsFonts m_fonts;
};

}  // namespace tools
