-- PPUC game kit: languages.
--
-- A game that speaks more than one language says which:
--
--   kit.i18n.languages{"en", "de", "it"}
--
-- That defines the operator setting `language` (an adjustment in ppuc's
-- service menu, by the language's own name: English, Deutsch, Italiano), and
-- every text the game shows is then given in all of them:
--
--   kit.t{en = "Shoot Again", de = "Schiess nochmal", it = "Tira ancora"}
--
-- kit.t picks the operator's language, falls back to English, then to any
-- language the text has. A plain string is returned as it is, so a game that
-- speaks one language never notices. A change at the machine is emitted as
-- "languageChanged" (code), for whatever shows text already.
--
-- What ppuc's scoreboard shows from its layout is translated there, by the
-- layout (scoreboard.yaml `translations:`); the kit tells it the language as
-- the scoreboard value `language`.

kit.i18n = {}

local NAMES = {en = "English", de = "Deutsch", it = "Italiano", fr = "Français", es = "Español",
               nl = "Nederlands"}
local codes, byName = {"en"}, {English = "en"}

function kit.i18n.languages(list)
  codes, byName = {}, {}
  local names = {}
  for _, code in ipairs(list) do
    local name = NAMES[code] or code
    codes[#codes + 1] = code
    byName[name] = code
    names[#names + 1] = name
  end
  kit.settings.define{
    {"language", names[1], values = names, label = "Language",
     about = "what the game says: scoreboard, callouts, mode names"},
  }
  -- The operator's choice is known from here on (ppuc hands the saved one
  -- back as the setting is defined): whatever shows text follows it.
  kit.emit("languageChanged", kit.language())
end

-- The operator's language as a code ("de"); the first one before any is set.
function kit.language()
  local ok, name = pcall(kit.setting, "language")
  return ok and byName[name] or codes[1]
end

-- Points with the language's thousands separator: 1,000,000 in English,
-- 1.000.000 otherwise (for texts; the scoreboard formats its own numbers).
function kit.points(n)
  local sep = kit.language() == "en" and "," or "."
  local sign = n < 0 and "-" or ""
  local out = tostring(math.floor(math.abs(n))):reverse():gsub("(%d%d%d)", "%1" .. sep):reverse()
  return sign .. (out:gsub("^%" .. sep, ""))
end

function kit.t(text)
  if type(text) ~= "table" then return text end
  local lang = kit.language()
  if text[lang] then return text[lang] end
  if text.en then return text.en end
  for _, code in ipairs(codes) do
    if text[code] then return text[code] end
  end
  local _, any = next(text)
  return any
end

kit.on("settingChanged", function(name)
  if name == "language" then kit.emit("languageChanged", kit.language()) end
end)
