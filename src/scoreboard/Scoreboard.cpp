#include "Scoreboard.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>

#include "BurnEffect.h"
#include "PpucLogoMask.h"
#include "SDL3/SDL.h"
#include "SDL3_image/SDL_image.h"
#ifdef PPUC_HAS_SDL3_TTF
#include "SDL3_ttf/SDL_ttf.h"
#endif

namespace scoreboard
{

Board::~Board() { Unload(); }

void Board::Unload()
{
  for (auto& [key, face] : m_faces)
  {
    for (auto& [cp, glyph] : face.glyphs)
    {
      if (glyph.texture) SDL_DestroyTexture(glyph.texture);
      if (glyph.shadow) SDL_DestroyTexture(glyph.shadow);
    }
#ifdef PPUC_HAS_SDL3_TTF
    if (face.font) TTF_CloseFont(face.font);
#endif
  }
  m_faces.clear();
  m_fontData.clear();  // after the faces that read it
  for (auto& [name, texture] : m_pictures)
  {
    if (texture) SDL_DestroyTexture(texture);
  }
  m_pictures.clear();
  if (m_frame) SDL_DestroyTexture(m_frame);
  if (m_idle) SDL_DestroyTexture(m_idle);
  if (m_logo) SDL_DestroyTexture(m_logo);
  m_frame = m_idle = m_logo = nullptr;
  m_renderer = nullptr;
}

size_t Board::GlyphCount() const
{
  size_t n = 0;
  for (const auto& [key, face] : m_faces) n += face.glyphs.size();
  return n;
}

int Board::PixelSize(int layoutSize) const
{
  const float scale = m_outputH > 0 ? static_cast<float>(m_outputH) / static_cast<float>(m_layout.height) : 1.0f;
  return std::max(4, static_cast<int>(std::lround(static_cast<float>(layoutSize) * scale)));
}

// Pictures and the font are read whole, in one go, and decoded from memory.
// Read through a file they cost many small reads (SDL_image's chunks,
// FreeType's glyph data as glyphs are drawn); in VPX's web build each read
// from the painter's thread waits for the browser's main thread, which made a
// board's first picture take minutes there instead of a second.
static SDL_Texture* LoadTexture(SDL_Renderer* renderer, const std::string& path, std::string* pError)
{
  size_t size = 0;
  void* data = SDL_LoadFile(path.c_str(), &size);
  SDL_IOStream* io = data != nullptr ? SDL_IOFromConstMem(data, size) : nullptr;
  SDL_Texture* texture = io != nullptr ? IMG_LoadTexture_IO(renderer, io, true) : nullptr;
  SDL_free(data);
  if (texture == nullptr && pError) *pError = path + ": " + SDL_GetError();
  return texture;
}

SDL_Texture* Board::Picture(const std::string& name)
{
  if (name.empty()) return nullptr;
  const auto it = m_pictures.find(name);
  if (it != m_pictures.end()) return it->second;
  std::string error;
  SDL_Texture* texture = LoadTexture(m_renderer, (std::filesystem::path(m_folder) / name).string(), &error);
  // To the host's log (VPX's), where a board has its warning hook: a picture
  // that does not load leaves its field empty, and SDL's own log does not
  // reach vpinball.log. Said once, the name is remembered as missing.
  if (texture == nullptr)
  {
    if (m_warn)
      Warn("Scoreboard: " + error);
    else
      SDL_Log("Scoreboard: %s", error.c_str());
  }
  m_pictures[name] = texture;
  return texture;
}

bool Board::Load(const Layout& layout, const std::string& folder, SDL_Renderer* renderer, std::string* pError)
{
  Unload();
#ifndef PPUC_HAS_SDL3_TTF
  (void)layout;
  (void)folder;
  (void)renderer;
  if (pError) *pError = "this build has no SDL_ttf, and the scoreboard is all text";
  return false;
#else
  if (!TTF_WasInit() && !TTF_Init())
  {
    if (pError) *pError = std::string("TTF_Init failed: ") + SDL_GetError();
    return false;
  }
  m_layout = layout;
  m_folder = folder;
  m_renderer = renderer;
  {
    const char* name = renderer != nullptr ? SDL_GetRendererName(renderer) : nullptr;
    m_softwareRenderer = name != nullptr && std::strcmp(name, SDL_SOFTWARE_RENDERER) == 0;
  }
  m_fontPath = (std::filesystem::path(folder) / layout.font).string();
  if (!std::filesystem::exists(m_fontPath))
  {
    if (pError) *pError = m_fontPath + ": no such font";
    m_renderer = nullptr;
    return false;
  }
  if (!layout.frame.empty() &&
      (m_frame = LoadTexture(renderer, (std::filesystem::path(folder) / layout.frame).string(), pError)) == nullptr)
  {
    Unload();
    return false;
  }
  if (!layout.idle.empty() &&
      (m_idle = LoadTexture(renderer, (std::filesystem::path(folder) / layout.idle).string(), pError)) == nullptr)
  {
    Unload();
    return false;
  }
  for (const Field& field : layout.fields)
  {
    if (field.type != Field::Type::Icons) continue;
    if (Picture(field.on) == nullptr || (!field.off.empty() && Picture(field.off) == nullptr))
    {
      if (pError) *pError = "an icon picture of the layout is missing, see the log";
      Unload();
      return false;
    }
  }
  return true;
#endif
}

Board::Face* Board::GetFace(const std::string& style, int pixelSize)
{
#ifdef PPUC_HAS_SDL3_TTF
  const auto key = std::make_pair(style, pixelSize);
  auto it = m_faces.find(key);
  if (it != m_faces.end()) return &it->second;
  if (m_fontData.empty())
  {
    size_t size = 0;
    void* data = SDL_LoadFile(m_fontPath.c_str(), &size);
    if (data != nullptr)
    {
      m_fontData.assign(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + size);
      SDL_free(data);
    }
  }
  Face face;
  // Every face reads the one copy in memory (see LoadTexture).
  SDL_IOStream* io = m_fontData.empty() ? nullptr : SDL_IOFromConstMem(m_fontData.data(), m_fontData.size());
  face.font = io != nullptr ? TTF_OpenFontIO(io, true, static_cast<float>(pixelSize)) : nullptr;
  if (face.font == nullptr)
  {
    Warn("Scoreboard: " + m_fontPath + " at " + std::to_string(pixelSize) + " px: " + SDL_GetError());
    return nullptr;
  }
  const auto styleIt = m_layout.styles.find(style);
  const Style faceStyle = styleIt != m_layout.styles.end() ? styleIt->second : Style{};
  face.pad = BurnPad(faceStyle, pixelSize);
  face.shadowOffset = ShadowOffset(faceStyle, pixelSize);
  return &m_faces.emplace(key, std::move(face)).first->second;
#else
  (void)style;
  (void)pixelSize;
  return nullptr;
#endif
}

static SDL_Texture* TextureFromRgba(SDL_Renderer* renderer, const std::vector<uint8_t>& rgba, int w, int h)
{
  SDL_Texture* texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, w, h);
  if (texture == nullptr) return nullptr;
  SDL_UpdateTexture(texture, nullptr, rgba.data(), w * 4);
  SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
  SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
  return texture;
}

#ifdef PPUC_HAS_SDL3_TTF
// A font renderer's coverage for some text, one byte per pixel.
static bool Coverage(TTF_Font* font, const char* utf8, std::vector<uint8_t>* out, int* w, int* h)
{
  SDL_Surface* surface = TTF_RenderText_Blended(font, utf8, 0, SDL_Color{255, 255, 255, 255});
  if (surface == nullptr) return false;
  SDL_Surface* rgba = SDL_ConvertSurface(surface, SDL_PIXELFORMAT_RGBA32);
  SDL_DestroySurface(surface);
  if (rgba == nullptr) return false;
  *w = rgba->w;
  *h = rgba->h;
  out->assign(static_cast<size_t>(rgba->w) * rgba->h, 0);
  for (int y = 0; y < rgba->h; ++y)
  {
    const uint8_t* row = static_cast<const uint8_t*>(rgba->pixels) + static_cast<size_t>(y) * rgba->pitch;
    for (int x = 0; x < rgba->w; ++x) (*out)[static_cast<size_t>(y) * rgba->w + x] = row[x * 4 + 3];
  }
  SDL_DestroySurface(rgba);
  return true;
}

static std::string EncodeUtf8(uint32_t cp)
{
  std::string s;
  if (cp < 0x80)
    s += static_cast<char>(cp);
  else if (cp < 0x800)
  {
    s += static_cast<char>(0xc0 | (cp >> 6));
    s += static_cast<char>(0x80 | (cp & 0x3f));
  }
  else if (cp < 0x10000)
  {
    s += static_cast<char>(0xe0 | (cp >> 12));
    s += static_cast<char>(0x80 | ((cp >> 6) & 0x3f));
    s += static_cast<char>(0x80 | (cp & 0x3f));
  }
  else
  {
    s += static_cast<char>(0xf0 | (cp >> 18));
    s += static_cast<char>(0x80 | ((cp >> 12) & 0x3f));
    s += static_cast<char>(0x80 | ((cp >> 6) & 0x3f));
    s += static_cast<char>(0x80 | (cp & 0x3f));
  }
  return s;
}
#endif

const Board::Glyph* Board::GetGlyph(Face* face, const std::string& style, int pixelSize, uint32_t codepoint)
{
  // A failed glyph is not final: the font renderer is shared with the host,
  // which may be loading fonts of its own at the same moment (VPX does, while
  // the plugin's first frame prepares every glyph), and a glyph lost then
  // would be missing from every score for the rest of the game. So it is tried
  // again on the next frames, a few times.
  constexpr int kAttempts = 20;
  auto it = face->glyphs.find(codepoint);
  if (it != face->glyphs.end())
  {
    const Glyph& known = it->second;
    if (known.texture || known.failures == 0 || known.failures >= kAttempts || m_drawCount < known.retryFrame)
      return &it->second;
  }
  Glyph glyph;
  if (it != face->glyphs.end()) glyph.failures = it->second.failures;
#ifdef PPUC_HAS_SDL3_TTF
  int advance = 0;
  int minx = 0, maxx = 0, miny = 0, maxy = 0;
  if (TTF_GetGlyphMetrics(face->font, codepoint, &minx, &maxx, &miny, &maxy, &advance)) glyph.advance = advance;
  if (codepoint != ' ')
  {
    std::vector<uint8_t> coverage;
    int w = 0, h = 0;
    if (Coverage(face->font, EncodeUtf8(codepoint).c_str(), &coverage, &w, &h))
    {
      const auto styleIt = m_layout.styles.find(style);
      const Style glyphStyle = styleIt != m_layout.styles.end() ? styleIt->second : Style{};
      std::vector<uint8_t> rgba;
      Burn(coverage.data(), w, h, glyphStyle, pixelSize, &rgba, &glyph.width, &glyph.height);
      glyph.texture = TextureFromRgba(m_renderer, rgba, glyph.width, glyph.height);
      if (glyph.texture && HasShadow(glyphStyle))
      {
        int sw = 0, sh = 0;
        BurnShadow(coverage.data(), w, h, glyphStyle, pixelSize, &rgba, &sw, &sh);
        glyph.shadow = TextureFromRgba(m_renderer, rgba, sw, sh);
      }
    }
    if (glyph.texture == nullptr)
    {
      if (glyph.failures == 0)
        Warn(std::format("Scoreboard: glyph U+{:04X} ({}, {} px) not made: {}; trying again", codepoint, style,
                         pixelSize, SDL_GetError()));
      ++glyph.failures;
      glyph.retryFrame = m_drawCount + 1;
    }
    else if (glyph.failures > 0)
    {
      Warn(std::format("Scoreboard: glyph U+{:04X} ({}, {} px) made after {} failure(s)", codepoint, style, pixelSize,
                       glyph.failures));
      glyph.failures = 0;
    }
  }
#else
  (void)style;
  (void)pixelSize;
#endif
  if (it != face->glyphs.end())
  {
    it->second = glyph;
    return &it->second;
  }
  return &face->glyphs.emplace(codepoint, glyph).first->second;
}

int Board::MeasureText(const std::string& text, const std::string& style, int pixelSize)
{
  Face* face = GetFace(style, pixelSize);
  if (face == nullptr) return 0;
  int width = 0;
  for (const uint32_t cp : DecodeUtf8(text))
  {
    const Glyph* glyph = GetGlyph(face, style, pixelSize, cp);
    width += glyph->advance;
  }
  return width;
}

void Board::DrawText(const std::string& text, const std::string& style, int pixelSize, float x, float y, Align align,
                     float room)
{
  Face* face = GetFace(style, pixelSize);
  if (face == nullptr || text.empty()) return;
  const int natural = MeasureText(text, style, pixelSize);
  // Shrunk textures rather than a smaller font: a score that grows past its
  // room would otherwise burn a new set of glyphs in the middle of a game.
  const float scale = room > 0.0f && natural > room ? room / static_cast<float>(natural) : 1.0f;
  const float width = static_cast<float>(natural) * scale;
  if (scale < 1.0f)
  {
    // The same middle of the line: the letters' box is the font's height.
    const Glyph* any = GetGlyph(face, style, pixelSize, '0');
    const float boxH = static_cast<float>(any->height - 2 * face->pad);
    y += boxH * (1.0f - scale) / 2.0f;
  }
  float pen = x;
  if (align == Align::Center) pen -= width / 2.0f;
  if (align == Align::Right) pen -= width;
  // Shadows first, all of them, then the letters: a shadow falls on the wood,
  // never on the letter next to it.
  const float start = pen;
  for (int pass = face->shadowOffset != 0 ? 0 : 1; pass < 2; ++pass)
  {
    pen = start;
    const float off = pass == 0 ? static_cast<float>(face->shadowOffset) * scale : 0.0f;
    for (const uint32_t cp : DecodeUtf8(text))
    {
      const Glyph* glyph = GetGlyph(face, style, pixelSize, cp);
      SDL_Texture* texture = pass == 0 ? glyph->shadow : glyph->texture;
      if (texture)
      {
        // Whole pixels at full size, so the burn stays crisp.
        const float left = scale < 1.0f ? pen : std::round(pen);
        const float top = scale < 1.0f ? y : std::round(y);
        const SDL_FRect dst{left - face->pad * scale + off, top - face->pad * scale + off,
                            static_cast<float>(glyph->width) * scale, static_cast<float>(glyph->height) * scale};
        SDL_SetTextureAlphaMod(texture, TextAlpha(1.0f));
        SDL_RenderTexture(m_renderer, texture, nullptr, &dst);
        SDL_SetTextureAlphaMod(texture, 255);
      }
      pen += static_cast<float>(glyph->advance) * scale;
    }
  }
}

void Board::DrawPosed(const std::string& text, const std::string& style, int pixelSize, float cx, float cy, float scale,
                      float alpha, const Callout* callout, uint64_t elapsedMs)
{
  Face* face = GetFace(style, pixelSize);
  if (face == nullptr || text.empty() || alpha <= 0.0f) return;
  const float width = static_cast<float>(MeasureText(text, style, pixelSize)) * scale;
  // The glyph boxes are the font's line height; their middle is close enough
  // to the middle of capitals and digits for a callout.
  const Glyph* any = nullptr;
  for (const uint32_t cp : DecodeUtf8(text))
  {
    any = GetGlyph(face, style, pixelSize, cp);
    if (any->texture) break;
  }
  if (any == nullptr) return;
  const float boxH = static_cast<float>(any->height - 2 * face->pad);
  float pen = cx - width / 2.0f;
  const float top = cy - boxH * scale / 2.0f;
  const float a = std::clamp(alpha, 0.0f, 1.0f);
  int letters = 0;
  for (const uint32_t cp : DecodeUtf8(text))
  {
    const Glyph* glyph = GetGlyph(face, style, pixelSize, cp);
    if (glyph->texture)
      ++letters;
    else if (cp != ' ' && m_missingSaid.insert({style, pixelSize, cp}).second)
      Warn(std::format("Scoreboard: '{}' drawn without U+{:04X} ({}, {} px, {} failure(s), advance {})", text, cp,
                       style, pixelSize, glyph->failures, glyph->advance));
  }
  const float start = pen;
  for (int pass = face->shadowOffset != 0 ? 0 : 1; pass < 2; ++pass)
  {
    pen = start;
    int index = 0;
    const float off = pass == 0 ? face->shadowOffset * scale : 0.0f;
    for (const uint32_t cp : DecodeUtf8(text))
    {
      const Glyph* glyph = GetGlyph(face, style, pixelSize, cp);
      SDL_Texture* texture = pass == 0 ? glyph->shadow : glyph->texture;
      if (glyph->texture)
      {
        const LetterPose letter = callout != nullptr ? LetterAt(*callout, elapsedMs, index, letters) : LetterPose{};
        ++index;
        if (texture && letter.alpha > 0.0f)
        {
          SDL_FRect dst{pen - face->pad * scale + off, top - face->pad * scale + off, glyph->width * scale,
                        glyph->height * scale};
          if (letter.scale != 1.0f)
          {
            // About the letter's own middle, so the word does not move.
            const float mx = dst.x + dst.w / 2.0f, my = dst.y + dst.h / 2.0f;
            dst.w *= letter.scale;
            dst.h *= letter.scale;
            dst.x = mx - dst.w / 2.0f;
            dst.y = my - dst.h / 2.0f;
          }
          SDL_SetTextureAlphaMod(texture, TextAlpha(a * letter.alpha));
          SDL_RenderTexture(m_renderer, texture, nullptr, &dst);
          if (pass == 1 && letter.flare > 0.0f)
          {
            // The iron's heat: the letter once more, added, white-hot and
            // cooling. Same texture, so nothing is made for it.
            SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_ADD);
            SDL_SetTextureAlphaMod(texture, static_cast<uint8_t>(a * letter.flare * 0.9f * 255.0f + 0.5f));
            SDL_RenderTexture(m_renderer, texture, nullptr, &dst);
            SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
          }
          SDL_SetTextureAlphaMod(texture, 255);
        }
      }
      pen += static_cast<float>(glyph->advance) * scale;
    }
  }
}

// SDL's software renderer blends a texture drawn at its own size and fully
// opaque with its fastest blitter, which turns any partly transparent pixel of
// it (a shadow, a glow) fully opaque in a picture that is itself see-through:
// over a scene video a word at rest wore a black blob, while the same word
// moving (scaled, or fading) was right. A hair short of opaque takes the
// modulating blitter, which is right. A GPU renderer, or a picture drawn over
// something opaque, is not affected and keeps full opacity.
uint8_t Board::TextAlpha(float alpha) const
{
  const auto value = static_cast<uint8_t>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f);
  return m_clampTextAlpha ? std::min<uint8_t>(value, 254) : value;
}

void Board::Warn(const std::string& message)
{
  if (m_warn)
    m_warn(message);
  else
    SDL_Log("%s", message.c_str());
}

void Board::StartCallout(const Callout& callout, uint64_t nowMs)
{
  const std::string spot = m_layout.spots.count(callout.spot) ? callout.spot : "center";
  auto it = m_callouts.find(spot);
  if (it != m_callouts.end() && nowMs >= it->second.startMs &&
      !CalloutReplaces(it->second.callout, nowMs - it->second.startMs, callout))
  {
    return;
  }
  ActiveCallout active;
  active.callout = callout;
  active.callout.spot = spot;
  active.startMs = nowMs;
  m_callouts[spot] = active;
}

// A callout showing, or one over and not yet taken off: the next draw
// removes it (DrawBoard), so a picture drawn only when something moves (VPX's
// painter) does not keep its last, faded frame - a pale shadow over a bright
// scene.
bool Board::Animating(uint64_t nowMs) const
{
  for (const auto& [spot, active] : m_callouts)
  {
    if (nowMs >= active.startMs) return true;
  }
  return false;
}

void Board::DrawCallout(const ActiveCallout& active, const Snapshot& snapshot, float sx, float sy, uint64_t nowMs)
{
  if (nowMs < active.startMs) return;
  const Callout& callout = active.callout;
  const CalloutPose pose = PoseAt(callout, nowMs - active.startMs);
  if (!pose.visible) return;
  const auto spotIt = m_layout.spots.find(callout.spot);
  if (spotIt == m_layout.spots.end()) return;
  const Spot& spot = spotIt->second;
  if (!callout.image.empty())
  {
    // A picture: its height the size, its middle on the spot, posed like a
    // text (pop, fade, slide, shake).
    SDL_Texture* texture = Picture(callout.image);
    if (texture == nullptr) return;
    float tw = 0, th = 0;
    SDL_GetTextureSize(texture, &tw, &th);
    if (tw <= 0 || th <= 0) return;
    const float h = (callout.size > 0 ? callout.size : spot.size) * sy * pose.scale;
    const float w = h * tw / th;
    const float cx = spot.x * sx + pose.dx * h;
    const float cy = spot.y * sy + pose.dy * h;
    const SDL_FRect dst{cx - w / 2.0f, cy - h / 2.0f, w, h};
    SDL_SetTextureAlphaModFloat(texture, std::clamp(pose.alpha, 0.0f, 1.0f));
    SDL_RenderTexture(m_renderer, texture, nullptr, &dst);
    SDL_SetTextureAlphaModFloat(texture, 1.0f);
    return;
  }
  const std::string& style = callout.style.empty() ? spot.style : callout.style;
  const int px = PixelSize(callout.size > 0 ? callout.size : spot.size);
  const std::string text = LocalizeNumber(m_layout, snapshot, callout.text);
  const float cx = spot.x * sx + pose.dx * px;
  const float cy = spot.y * sy + pose.dy * px;
  // A callout over the scene stays in the scene: shrunk to 90 % of the
  // window's width when it is wider, and clipped there, so the zoom of a long
  // word never paints over the frame.
  const SDL_Rect window{static_cast<int>(m_layout.windowX * sx), static_cast<int>(m_layout.windowY * sy),
                        static_cast<int>(m_layout.windowW * sx), static_cast<int>(m_layout.windowH * sy)};
  const bool inWindow = cx >= window.x && cx < window.x + window.w && cy >= window.y && cy < window.y + window.h;
  float fit = 1.0f;
  if (inWindow)
  {
    const float width = static_cast<float>(MeasureText(text, style, px));
    const float room = window.w * 0.9f;
    if (width > room) fit = room / width;
    SDL_SetRenderClipRect(m_renderer, &window);
  }
  DrawPosed(text, style, px, cx, cy, pose.scale * fit, pose.alpha, &callout, nowMs - active.startMs);
  if (inWindow) SDL_SetRenderClipRect(m_renderer, nullptr);
}

void Board::Prepare(const std::string& text, const std::string& style, int pixelSize)
{
  Face* face = GetFace(style, pixelSize);
  if (face == nullptr) return;
  for (const uint32_t cp : DecodeUtf8(text)) GetGlyph(face, style, pixelSize, cp);
}

// The PPUC brand: the emblem from the boot splash, burnt like everything else
// on the board. Made once at the size it is shown at.
bool Board::MakeLogo(int pixelSize, std::string* pError)
{
  if (m_logo) SDL_DestroyTexture(m_logo);
  m_logo = nullptr;
  SDL_IOStream* io = SDL_IOFromConstMem(kPpucLogoMaskPng, kPpucLogoMaskPng_len);
  SDL_Surface* loaded = io ? IMG_Load_IO(io, true) : nullptr;
  SDL_Surface* mask = loaded ? SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_RGBA32) : nullptr;
  if (loaded) SDL_DestroySurface(loaded);
  if (mask == nullptr)
  {
    if (pError) *pError = std::string("the PPUC logo: ") + SDL_GetError();
    return false;
  }
  std::vector<uint8_t> source(static_cast<size_t>(mask->w) * mask->h);
  for (int y = 0; y < mask->h; ++y)
  {
    const uint8_t* row = static_cast<const uint8_t*>(mask->pixels) + static_cast<size_t>(y) * mask->pitch;
    for (int x = 0; x < mask->w; ++x) source[static_cast<size_t>(y) * mask->w + x] = row[x * 4];
  }
  const int size = std::max(8, pixelSize);
  std::vector<uint8_t> coverage = ScaleCoverage(source.data(), mask->w, mask->h, size, size);
  SDL_DestroySurface(mask);

  const auto styleIt = m_layout.styles.find(m_layout.logoStyle);
  std::vector<uint8_t> rgba;
  int w = 0, h = 0;
  // Burnt as if it were small type: the ring lettering is fine detail, and
  // a scorch sized for the whole emblem would char it into one blot.
  Burn(coverage.data(), size, size, styleIt != m_layout.styles.end() ? styleIt->second : Style{},
       std::max(12, size / 7), &rgba, &w, &h);
  m_logo = TextureFromRgba(m_renderer, rgba, w, h);
  m_logoPixels = size;
  if (m_logo == nullptr && pError) *pError = SDL_GetError();
  return m_logo != nullptr;
}

static void SetDrawColor(SDL_Renderer* renderer, uint32_t rgba)
{
  SDL_SetRenderDrawColor(renderer, static_cast<Uint8>(rgba >> 24), static_cast<Uint8>(rgba >> 16),
                         static_cast<Uint8>(rgba >> 8), static_cast<Uint8>(rgba));
}

void Board::DrawVideo(const VideoFrame& video, const SDL_FRect& area)
{
  if (video.width <= 0 || video.height <= 0 || area.w <= 0 || area.h <= 0) return;
  // The canvas keeps its shape, in the middle of the area; what is beside it
  // is black.
  const float scale = std::min(area.w / static_cast<float>(video.width), area.h / static_cast<float>(video.height));
  const float ox = area.x + (area.w - video.width * scale) / 2.0f;
  const float oy = area.y + (area.h - video.height * scale) / 2.0f;
  Uint8 r = 0, g = 0, b = 0, a = 0;
  SDL_GetRenderDrawColor(m_renderer, &r, &g, &b, &a);
  SDL_BlendMode blend = SDL_BLENDMODE_NONE;
  SDL_GetRenderDrawBlendMode(m_renderer, &blend);
  SDL_SetRenderDrawBlendMode(m_renderer, SDL_BLENDMODE_BLEND);
  SDL_SetRenderDrawColor(m_renderer, 0, 0, 0, 255);
  SDL_RenderFillRect(m_renderer, &area);
  const SDL_Rect clip{static_cast<int>(std::floor(ox)), static_cast<int>(std::floor(oy)),
                      static_cast<int>(std::ceil(video.width * scale)),
                      static_cast<int>(std::ceil(video.height * scale))};
  SDL_SetRenderClipRect(m_renderer, &clip);
  const auto X = [&](float x) { return ox + x * scale; };
  const auto Y = [&](float y) { return oy + y * scale; };
  if (video.mode != m_videoMode)
  {
    // A mode's pictures are made into textures before its first frame, not
    // while it plays.
    m_videoMode = video.mode;
    for (const std::string& name : video.images) Picture(video.folder + name);
  }
  for (const VideoCommand& c : video.commands)
  {
    SDL_SetRenderDrawBlendMode(m_renderer, c.additive ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND);
    switch (c.kind)
    {
      case VideoCommand::Kind::Clear:
      {
        SetDrawColor(m_renderer, c.rgba);
        const SDL_FRect all{X(0), Y(0), video.width * scale, video.height * scale};
        SDL_RenderFillRect(m_renderer, &all);
        break;
      }
      case VideoCommand::Kind::Rect:
      case VideoCommand::Kind::Fill:
      {
        SetDrawColor(m_renderer, c.rgba);
        const SDL_FRect rect{X(c.x), Y(c.y), c.w * scale, c.h * scale};
        if (c.kind == VideoCommand::Kind::Fill)
          SDL_RenderFillRect(m_renderer, &rect);
        else
          SDL_RenderRect(m_renderer, &rect);
        break;
      }
      case VideoCommand::Kind::Line:
        SetDrawColor(m_renderer, c.rgba);
        SDL_RenderLine(m_renderer, X(c.x), Y(c.y), X(c.w), Y(c.h));
        break;
      case VideoCommand::Kind::Circle:
      case VideoCommand::Kind::FilledCircle:
      {
        // Enough sides to look round at its size on the screen.
        const float radius = c.w * scale;
        const int sides = std::clamp(static_cast<int>(radius * 0.8f), 12, 96);
        const float cx = X(c.x), cy = Y(c.y);
        if (c.kind == VideoCommand::Kind::Circle)
        {
          SetDrawColor(m_renderer, c.rgba);
          std::vector<SDL_FPoint> points(static_cast<size_t>(sides) + 1);
          for (int i = 0; i <= sides; ++i)
          {
            const float t = 6.2831853f * static_cast<float>(i) / static_cast<float>(sides);
            points[static_cast<size_t>(i)] = {cx + std::cos(t) * radius, cy + std::sin(t) * radius};
          }
          SDL_RenderLines(m_renderer, points.data(), static_cast<int>(points.size()));
        }
        else
        {
          const SDL_FColor color{
              static_cast<float>((c.rgba >> 24) & 0xff) / 255.0f, static_cast<float>((c.rgba >> 16) & 0xff) / 255.0f,
              static_cast<float>((c.rgba >> 8) & 0xff) / 255.0f, static_cast<float>(c.rgba & 0xff) / 255.0f};
          std::vector<SDL_Vertex> vertices(static_cast<size_t>(sides) + 1);
          std::vector<int> indices;
          indices.reserve(static_cast<size_t>(sides) * 3);
          vertices[0] = {{cx, cy}, color, {0, 0}};
          for (int i = 0; i < sides; ++i)
          {
            const float t = 6.2831853f * static_cast<float>(i) / static_cast<float>(sides);
            vertices[static_cast<size_t>(i) + 1] = {
                {cx + std::cos(t) * radius, cy + std::sin(t) * radius}, color, {0, 0}};
            indices.push_back(0);
            indices.push_back(i + 1);
            indices.push_back(i + 1 < sides ? i + 2 : 1);
          }
          SDL_RenderGeometry(m_renderer, nullptr, vertices.data(), static_cast<int>(vertices.size()), indices.data(),
                             static_cast<int>(indices.size()));
        }
        break;
      }
      case VideoCommand::Kind::Text:
      {
        const int px = std::max(4, static_cast<int>(std::lround(c.size * scale)));
        DrawText(c.text, c.style, px, X(c.x), Y(c.y), c.align);
        break;
      }
      case VideoCommand::Kind::Image:
      {
        SDL_Texture* texture = Picture(video.folder + c.text);
        if (texture == nullptr) break;
        float tw = 0, th = 0;
        SDL_GetTextureSize(texture, &tw, &th);
        SDL_FRect src{0, 0, tw, th};
        if (c.frameW > 0 && c.frameH > 0 && c.frameW <= tw && c.frameH <= th)
        {
          const int columns = std::max(1, static_cast<int>(tw) / c.frameW);
          const int rows = std::max(1, static_cast<int>(th) / c.frameH);
          const int frame = ((c.frame % (columns * rows)) + columns * rows) % (columns * rows);
          src = {static_cast<float>(frame % columns * c.frameW), static_cast<float>(frame / columns * c.frameH),
                 static_cast<float>(c.frameW), static_cast<float>(c.frameH)};
        }
        // A picture's pixels are the canvas's units.
        const float w = src.w * c.w * scale;
        const float h = src.h * c.h * scale;
        float x = X(c.x), y = Y(c.y);
        if (c.anchor == VideoCommand::Anchor::Center)
        {
          x -= w / 2.0f;
          y -= h / 2.0f;
        }
        else if (c.anchor == VideoCommand::Anchor::Bottom)
        {
          x -= w / 2.0f;
          y -= h;
        }
        const SDL_FRect dst{x, y, w, h};
        SDL_SetTextureColorMod(texture, static_cast<Uint8>(c.rgba >> 24), static_cast<Uint8>(c.rgba >> 16),
                               static_cast<Uint8>(c.rgba >> 8));
        SDL_SetTextureAlphaMod(texture, static_cast<Uint8>(c.rgba));
        SDL_SetTextureBlendMode(texture, c.additive ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND);
        SDL_RenderTextureRotated(m_renderer, texture, &src, &dst, c.angle, nullptr,
                                 c.flip ? SDL_FLIP_HORIZONTAL : SDL_FLIP_NONE);
        SDL_SetTextureColorMod(texture, 255, 255, 255);
        SDL_SetTextureAlphaMod(texture, 255);
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        break;
      }
    }
  }
  SDL_SetRenderClipRect(m_renderer, nullptr);
  SDL_SetRenderDrawBlendMode(m_renderer, blend);
  SDL_SetRenderDrawColor(m_renderer, r, g, b, a);
}

void Board::Draw(int w, int h, const Snapshot& snapshot, bool fillWindow, uint64_t nowMs, const VideoFrame* video)
{
  ++m_drawCount;
  if (m_renderer == nullptr || w <= 0 || h <= 0) return;
  // The board keeps its own shape: on a screen of another shape (a 21:9
  // monitor, a 4:3 one) it is the largest board that fits, in the middle, and
  // the rest is black. Stretched, the frame would widen while the type and the
  // brand, made at the board's height, would not, and the logo would leave its
  // plate.
  const float fit = std::min(static_cast<float>(w) / static_cast<float>(m_layout.width),
                             static_cast<float>(h) / static_cast<float>(m_layout.height));
  const int bw = std::max(1, static_cast<int>(std::lround(m_layout.width * fit)));
  const int bh = std::max(1, static_cast<int>(std::lround(m_layout.height * fit)));
  const int bx = (w - bw) / 2;
  const int by = (h - bh) / 2;
  if (bw == w && bh == h)
  {
    DrawBoard(w, h, snapshot, fillWindow, nowMs, video);
    return;
  }
  Uint8 r = 0, g = 0, b = 0, a = 0;
  SDL_GetRenderDrawColor(m_renderer, &r, &g, &b, &a);
  SDL_SetRenderDrawColor(m_renderer, 0, 0, 0, 255);
  // Opaque even over a backglass video: whatever plays there was not made for
  // the strips beside the board.
  const SDL_FRect bars[2] = {
      bw < w ? SDL_FRect{0, 0, static_cast<float>(bx), static_cast<float>(h)}
             : SDL_FRect{0, 0, static_cast<float>(w), static_cast<float>(by)},
      bw < w ? SDL_FRect{static_cast<float>(bx + bw), 0, static_cast<float>(w - bx - bw), static_cast<float>(h)}
             : SDL_FRect{0, static_cast<float>(by + bh), static_cast<float>(w), static_cast<float>(h - by - bh)}};
  SDL_RenderFillRects(m_renderer, bars, 2);
  SDL_SetRenderDrawColor(m_renderer, r, g, b, a);

  // Everything below draws in board coordinates; a clip rectangle a callout
  // sets is relative to this viewport too.
  const SDL_Rect viewport{bx, by, bw, bh};
  SDL_SetRenderViewport(m_renderer, &viewport);
  DrawBoard(bw, bh, snapshot, fillWindow, nowMs, video);
  SDL_SetRenderViewport(m_renderer, nullptr);
}

void Board::DrawAt(int x, int y, int w, int h, const Snapshot& snapshot, bool fillWindow, uint64_t nowMs,
                   const VideoFrame* video)
{
  ++m_drawCount;
  if (m_renderer == nullptr || w <= 0 || h <= 0) return;
  const SDL_Rect viewport{x, y, w, h};
  SDL_SetRenderViewport(m_renderer, &viewport);
  DrawBoard(w, h, snapshot, fillWindow, nowMs, video);
  SDL_SetRenderViewport(m_renderer, nullptr);
}

void Board::DrawBoard(int w, int h, const Snapshot& snapshot, bool fillWindow, uint64_t nowMs, const VideoFrame* video)
{
  m_clampTextAlpha = m_softwareRenderer && !fillWindow;
  if (w != m_outputW || h != m_outputH)
  {
    // A new output size: glyphs and the brand are remade at the size they will
    // be shown at, so nothing is scaled and nothing goes soft.
    for (auto& [key, face] : m_faces)
    {
      for (auto& [cp, glyph] : face.glyphs)
      {
        if (glyph.texture) SDL_DestroyTexture(glyph.texture);
        if (glyph.shadow) SDL_DestroyTexture(glyph.shadow);
      }
#ifdef PPUC_HAS_SDL3_TTF
      if (face.font) TTF_CloseFont(face.font);
#endif
    }
    m_faces.clear();
    m_outputW = w;
    m_outputH = h;
    MakeLogo(PixelSize(m_layout.logoSize), nullptr);
    for (const Field& field : m_layout.fields)
    {
      if (field.type == Field::Type::Icons) continue;
      const int px = PixelSize(field.size);
      Prepare("0123456789,PS ", field.style, px);
      Prepare(field.text, field.style, px);
      Prepare(field.freePlayText, field.style, px);
      Prepare(".", field.style, px);
      // Every language's words, so switching at the machine is instant.
      for (const auto& [lang, translation] : m_layout.translations)
        for (const auto& [from, to] : translation.texts) Prepare(to, field.style, px);
      Prepare(field.format, field.style, px);
      for (const auto& [name, items] : m_layout.lists)
        for (const std::string& item : items) Prepare(item, field.style, px);
    }
    // Callouts: digits and the layout's words, at every spot's size.
    for (const auto& [name, spot] : m_layout.spots)
    {
      if (spot.image) continue;
      const int px = PixelSize(spot.size);
      Prepare("0123456789,", spot.style, px);
      for (const std::string& word : m_layout.calloutWords) Prepare(word, spot.style, px);
    }
  }

  const float sx = static_cast<float>(w) / static_cast<float>(m_layout.width);
  const float sy = static_cast<float>(h) / static_cast<float>(m_layout.height);

  const bool videoInWindow = video != nullptr && video->active && !video->board;
  const SDL_FRect window{m_layout.windowX * sx, m_layout.windowY * sy, m_layout.windowW * sx, m_layout.windowH * sy};
  if (fillWindow && m_idle && !videoInWindow)
  {
    SDL_RenderTexture(m_renderer, m_idle, nullptr, &window);
  }
  // A video mode plays where the scene video would, under the frame.
  if (videoInWindow) DrawVideo(*video, window);
  if (m_frame) SDL_RenderTexture(m_renderer, m_frame, nullptr, nullptr);

  const int featured = FeaturedPlayer(snapshot);
  for (const Field& field : m_layout.fields)
  {
    if (!FieldVisible(field, snapshot)) continue;
    const int px = PixelSize(field.size);
    const float x = field.x * sx;
    const float y = field.y * sy;
    switch (field.type)
    {
      case Field::Type::Text:
        DrawText(ExpandText(Translate(m_layout, snapshot, FieldText(field, snapshot)), m_layout, snapshot), field.style,
                 px, x, y, field.align, field.width * sx);
        break;
      case Field::Type::CurrentScore:
        if (featured > 0)
        {
          DrawText(FormatScore(snapshot.facts.scores[featured - 1], ThousandsSeparator(m_layout, snapshot)),
                   field.style, px, x, y, field.align, field.width * sx);
        }
        break;
      case Field::Type::OtherScores:
      {
        const std::vector<int> others = OtherPlayers(snapshot);
        if (others.empty()) break;
        const float slot = field.width * sx / static_cast<float>(others.size());
        for (size_t k = 0; k < others.size(); ++k)
        {
          const int p = others[k];
          std::string text = Translate(m_layout, snapshot, field.format);
          const size_t n = text.find("{n}");
          if (n != std::string::npos) text.replace(n, 3, std::to_string(p));
          const size_t s = text.find("{score}");
          if (s != std::string::npos)
            text.replace(s, 7, FormatScore(snapshot.facts.scores[p - 1], ThousandsSeparator(m_layout, snapshot)));
          DrawText(text, field.style, px, x + slot * (static_cast<float>(k) + 0.5f), y, Align::Center, slot * 0.95f);
        }
        break;
      }
      case Field::Type::Icons:
      {
        const std::vector<bool> lit = IconsLit(field, m_layout, snapshot);
        SDL_Texture* on = Picture(field.on);
        SDL_Texture* off = Picture(field.off);
        for (int i = 0; i < field.count; ++i)
        {
          SDL_Texture* texture = lit[static_cast<size_t>(i)] ? on : off;
          if (texture == nullptr) continue;
          float tw = static_cast<float>(field.iconWidth);
          float th = static_cast<float>(field.iconHeight);
          if (tw <= 0 || th <= 0) SDL_GetTextureSize(texture, &tw, &th);
          const int col = field.columns > 0 ? i % field.columns : i;
          const int row = field.columns > 0 ? i / field.columns : 0;
          const float ix = field.columns > 0 ? field.x + col * field.dx : field.x + i * field.dx;
          const float iy = field.columns > 0 ? field.y + row * field.dy : field.y + i * field.dy;
          const SDL_FRect dst{ix * sx, iy * sy, tw * sx, th * sy};
          SDL_RenderTexture(m_renderer, texture, nullptr, &dst);
        }
        break;
      }
    }
  }

  for (auto it = m_callouts.begin(); it != m_callouts.end();)
  {
    if (nowMs >= it->second.startMs && !PoseAt(it->second.callout, nowMs - it->second.startMs).visible)
    {
      it = m_callouts.erase(it);
      continue;
    }
    if (it->second.callout.image.empty()) DrawCallout(it->second, snapshot, sx, sy, nowMs);
    ++it;
  }

  // A video mode that takes the whole board covers it, all but the brand.
  if (video != nullptr && video->active && video->board)
  {
    DrawVideo(*video, SDL_FRect{0, 0, static_cast<float>(w), static_cast<float>(h)});
  }

  // Pictures (a mark) over everything, the video mode's too.
  for (const auto& [spot, active] : m_callouts)
  {
    if (!active.callout.image.empty()) DrawCallout(active, snapshot, sx, sy, nowMs);
  }

  // The brand last, so nothing can cover it.
  if (m_logo)
  {
    float lw = 0, lh = 0;
    SDL_GetTextureSize(m_logo, &lw, &lh);
    const float pad = (lw - m_logoPixels) / 2.0f;
    const float margin = m_layout.logoMargin * sx;
    const bool right = m_layout.logoCorner == Corner::TopRight || m_layout.logoCorner == Corner::BottomRight;
    const bool bottom = m_layout.logoCorner == Corner::BottomLeft || m_layout.logoCorner == Corner::BottomRight;
    const float lx = right ? w - margin - m_logoPixels - pad : margin - pad;
    const float ly = bottom ? h - margin - m_logoPixels - pad : margin - pad;
    const SDL_FRect dst{std::round(lx), std::round(ly), lw, lh};
    SDL_RenderTexture(m_renderer, m_logo, nullptr, &dst);
  }
}

}  // namespace scoreboard
