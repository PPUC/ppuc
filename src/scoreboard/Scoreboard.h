#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "ScoreboardModel.h"

struct SDL_Renderer;
struct SDL_FRect;
struct SDL_Texture;
struct TTF_Font;

namespace scoreboard
{

// Draws a scoreboard layout into an SDL renderer.
//
// Everything it draws is made once: the frame and the pictures are textures,
// every glyph is burnt once per style and size and kept, the PPUC brand is one
// texture. A frame is then the frame texture plus a few dozen small copies, which
// is nothing next to the scene video under it. Drawing makes no new texture
// unless a text uses a character that was never drawn before.
//
// Belongs to the thread of the renderer it was loaded into, like the renderer.
class Board
{
 public:
  Board() = default;
  ~Board();
  // Where the board's warnings go (a glyph not made, a picture not loaded).
  // Without one they go to SDL_Log, which a host such as VPX may not show.
  using WarnFn = std::function<void(const std::string&)>;
  void SetWarn(WarnFn warn) { m_warn = std::move(warn); }
  Board(const Board&) = delete;
  Board& operator=(const Board&) = delete;

  // `folder` holds the layout's pictures and font. Prepares the glyphs every
  // field can show, so the first score of a game does not wait for them.
  bool Load(const Layout& layout, const std::string& folder, SDL_Renderer* renderer, std::string* pError);
  void Unload();
  bool Loaded() const { return m_renderer != nullptr; }
  SDL_Renderer* Renderer() const { return m_renderer; }
  const Layout& GetLayout() const { return m_layout; }

  // On top of what the renderer holds, scaled from the layout's size to the
  // largest rectangle of the layout's shape that fits w x h, in the middle; the
  // strips beside it (a 21:9 screen) or above and below are painted black.
  // `fillWindow`: put the idle picture into the window first, for when no
  // video plays behind the frame.
  // `nowMs` moves the callout; any clock, as long as it is the one
  // StartCallout was given.
  // `video`: a running video mode's frame, drawn in the window under the
  // frame picture (or over the whole board, the brand still on top).
  void Draw(int w, int h, const Snapshot& snapshot, bool fillWindow, uint64_t nowMs, const VideoFrame* video = nullptr);
  // The board in exactly (x, y, w, h) of the render target, whose shape the
  // caller made the board's (BackglassBoardRect): over a B2S backglass, which
  // shows around it. No bars.
  void DrawAt(int x, int y, int w, int h, const Snapshot& snapshot, bool fillWindow, uint64_t nowMs,
              const VideoFrame* video = nullptr);

  // Shows a callout from `nowMs` on, unless one of higher priority is still
  // showing in the same spot.
  void StartCallout(const Callout& callout, uint64_t nowMs);
  // A callout is moving: whoever draws only on change has to draw every frame.
  bool Animating(uint64_t nowMs) const;

  // How many glyph textures exist, for the tests and the log.
  size_t GlyphCount() const;

 private:
  struct Glyph
  {
    SDL_Texture* texture = nullptr;
    SDL_Texture* shadow = nullptr;  // same size, for a style with a shadow
    int width = 0;                  // the texture, scorch included
    int height = 0;
    int advance = 0;
    // A glyph whose rendering failed is tried again on later frames (see
    // GetGlyph); a glyph without ink (a space) has no texture and no failure.
    int failures = 0;
    uint64_t retryFrame = 0;
  };
  struct Face
  {
    TTF_Font* font = nullptr;
    int pad = 0;
    int shadowOffset = 0;  // 0: no shadow
    std::map<uint32_t, Glyph> glyphs;
  };

  Face* GetFace(const std::string& style, int pixelSize);
  const Glyph* GetGlyph(Face* face, const std::string& style, int pixelSize, uint32_t codepoint);
  int MeasureText(const std::string& text, const std::string& style, int pixelSize);
  // `room` above 0: a text wider than that is drawn smaller to fit, around the
  // middle of its line, so a score never runs into the labels beside it.
  void DrawText(const std::string& text, const std::string& style, int pixelSize, float x, float y, Align align,
                float room = 0.0f);
  // Centred on cx, cy, scaled about that point, with an opacity. With a
  // callout, its letters are posed one by one as well (LetterAt).
  void DrawPosed(const std::string& text, const std::string& style, int pixelSize, float cx, float cy, float scale,
                 float alpha, const Callout* callout = nullptr, uint64_t elapsedMs = 0);
  struct ActiveCallout
  {
    Callout callout;
    uint64_t startMs = 0;
  };
  void DrawCallout(const ActiveCallout& active, const Snapshot& snapshot, float sx, float sy, uint64_t nowMs);
  void Prepare(const std::string& text, const std::string& style, int pixelSize);
  SDL_Texture* Picture(const std::string& name);
  bool MakeLogo(int pixelSize, std::string* pError);
  int PixelSize(int layoutSize) const;
  // Draw() inside the board's own rectangle, w x h of the layout's shape.
  void DrawBoard(int w, int h, const Snapshot& snapshot, bool fillWindow, uint64_t nowMs, const VideoFrame* video);
  // A video mode's frame scaled into `area` keeping its shape, clipped to it.
  void DrawVideo(const VideoFrame& video, const SDL_FRect& area);
  // The mode whose pictures were loaded last.
  std::string m_videoMode;

  Layout m_layout;
  std::string m_folder;
  std::string m_fontPath;
  // The font file, read once; every face reads it from here (Scoreboard.cpp,
  // LoadTexture). Freed after the faces.
  std::vector<uint8_t> m_fontData;
  SDL_Renderer* m_renderer = nullptr;
  SDL_Texture* m_frame = nullptr;
  uint64_t m_drawCount = 0;  // Draw calls, for spacing glyph retries
  // SDL's software renderer, drawing a picture whose window stays see-through:
  // its fastest blend (whole size, fully opaque) gets the picture's own alpha
  // wrong, so texts are drawn a hair short of opaque. See TextAlpha.
  bool m_softwareRenderer = false;
  bool m_clampTextAlpha = false;
  uint8_t TextAlpha(float alpha) const;
  WarnFn m_warn;
  // (style, pixel size, codepoint) of the characters a drawing found without
  // a glyph, each said once
  std::set<std::tuple<std::string, int, uint32_t>> m_missingSaid;
  void Warn(const std::string& message);
  SDL_Texture* m_idle = nullptr;
  SDL_Texture* m_logo = nullptr;
  int m_logoPixels = 0;
  std::map<std::string, SDL_Texture*> m_pictures;
  std::map<std::pair<std::string, int>, Face> m_faces;
  // One callout per spot: "PROMOTED" in the middle and the new rank under it
  // show together; a second one for the same spot takes the first's place.
  std::map<std::string, ActiveCallout> m_callouts;
  // Output size the glyphs were made for; a change remakes them.
  int m_outputW = 0;
  int m_outputH = 0;
};

}  // namespace scoreboard
