-- kit.video.stack: falling pieces to stack (0200-kit-video.lua).
--
-- Pieces of the skin's set fall into a well, one after the other: "left"
-- and "right" move the falling one (held: again and again), "rotate" turns
-- it a quarter, "drop" lets it fall at once. A full row empties and the
-- rows above sink; the more rows at once, the more points. The pieces fall
-- faster with every few rows. Filling `goal` rows wins (the end comes at
-- once); a piece that finds no room, or the time, ends the game.
-- result.score is the points, result.won whether the goal was reached.
--
-- The default set is the West's, in pieces of two to five cells: a barrel,
-- a plank, a crate, a revolver, a hat, a saddle, a horseshoe.
--
-- The skin (with its defaults):
--   name                      the video mode's name (required)
--   size = {640, 360}
--   columns = 10, rows = 16   the well
--   seconds = 90, goal = 10   rows to fill
--   fall = {0.8, 0.15}        seconds a step at first, and at the fastest
--   faster = 3                rows filled for each step faster (of 8)
--   pieces = {{name, cells = {{x, y}, ...}, color, image}, ...}
--                             cells from the piece's corner; image a key of
--                             images, drawn on each cell (one cell's size)
--   points = {1, 3, 6, 10, 15}  for 1, 2, 3, 4, 5 rows at once
--   controls = {left = {"left"}, right = {"right"}, rotate = {"lockbar"},
--               drop = {"launch"}}
--   colors = {back, well, edge, grid, hud, life, time, timeLow}
--   texts = {win, lose}, images, sounds = {move, rotate, land, row, win, lose}
--   style = "notice"
--   (started with {demo = true} the game plays itself)

local defaults = {
  grace = 4,   -- seconds past the time for the end's picture, before the engine's limit
  size = {640, 360}, columns = 10, rows = 16, seconds = 90, goal = 10,
  fall = {0.8, 0.15}, faster = 3,
  pieces = {
    {name = "barrel", cells = {{0, 0}, {0, 1}}, color = "8A5A2A"},
    {name = "plank", cells = {{0, 0}, {1, 0}, {2, 0}}, color = "B08048"},
    {name = "crate", cells = {{0, 0}, {1, 0}, {0, 1}, {1, 1}}, color = "9A6A30"},
    {name = "revolver", cells = {{0, 0}, {1, 0}, {2, 0}, {2, 1}}, color = "707070"},
    {name = "hat", cells = {{1, 0}, {0, 1}, {1, 1}, {2, 1}}, color = "3A2818"},
    {name = "saddle", cells = {{0, 0}, {1, 0}, {1, 1}, {2, 1}}, color = "7A3A1A"},
    {name = "horseshoe", cells = {{0, 0}, {2, 0}, {0, 1}, {1, 1}, {2, 1}}, color = "A0A0A8"},
  },
  points = {1, 3, 6, 10, 15},
  controls = {left = {"left"}, right = {"right"}, rotate = {"lockbar"}, drop = {"launch"}},
  colors = {back = "2A1A10", well = "1A1008", edge = "6A4A28", grid = "2A1C10", hud = "00000080",
            life = "E8C080", time = "E0C040", timeLow = "FF3030"},
  texts = {win = "WELL STACKED", lose = "NO ROOM"},
  images = {}, sounds = {}, style = "notice", lives = 0,
}

kit.video.register("stack", defaults, function(S)
  local W, H = S.size[1], S.size[2]
  local V = kit.video
  local C, R = S.columns, S.rows
  local cell = math.floor((H - 40) / R)
  local left0 = math.floor((W - C * cell) / 2)
  local top0 = 6

  local function rotated(cells)
    -- a quarter turn clockwise, moved back to the corner
    local out, minX, minY = {}, math.huge, math.huge
    for _, c in ipairs(cells) do
      local x, y = -c[2], c[1]
      out[#out + 1] = {x, y}
      minX, minY = math.min(minX, x), math.min(minY, y)
    end
    for _, c in ipairs(out) do c[1], c[2] = c[1] - minX, c[2] - minY end
    return out
  end

  local function fits(state, cells, px, py)
    for _, c in ipairs(cells) do
      local x, y = px + c[1], py + c[2]
      if x < 0 or x >= C or y >= R then return false end
      if y >= 0 and state.grid[y][x] then return false end
    end
    return true
  end

  local function spawn(state)
    local p = S.pieces[math.random(#S.pieces)]
    local width = 0
    for _, c in ipairs(p.cells) do width = math.max(width, c[1] + 1) end
    state.piece = {kind = p, cells = p.cells, x = math.floor((C - width) / 2), y = 0}
    state.plan = nil
    if not fits(state, state.piece.cells, state.piece.x, state.piece.y) then
      state.piece = nil
      state.ending = {won = false, age = 0}
      V.sound(S, "lose")
    end
  end

  local function step(state)
    return S.fall[1] - (S.fall[1] - S.fall[2]) * math.min(1, math.floor(state.lines / S.faster) / 8)
  end

  local function land(state)
    local p = state.piece
    for _, c in ipairs(p.cells) do
      local y = p.y + c[2]
      if y >= 0 then state.grid[y][p.x + c[1]] = p.kind end
    end
    V.sound(S, "land")
    local full = 0
    local y = R - 1
    while y >= 0 do
      local n = 0
      for x = 0, C - 1 do if state.grid[y][x] then n = n + 1 end end
      if n == C then
        full = full + 1
        for yy = y, 1, -1 do state.grid[yy] = state.grid[yy - 1] end
        state.grid[0] = {}
      else
        y = y - 1
      end
    end
    if full > 0 then
      state.lines = state.lines + full
      state.score = state.score + (S.points[math.min(full, #S.points)] or full)
      state.flash = 0.25
      V.sound(S, "row")
      if state.lines >= S.goal then
        state.piece = nil
        state.ending = {won = true, age = 0}
        V.sound(S, "win")
        return
      end
    end
    spawn(state)
  end

  local function move(state, dx)
    local p = state.piece
    if p and fits(state, p.cells, p.x + dx, p.y) then
      p.x = p.x + dx
      V.sound(S, "move")
    end
  end

  local function turn(state)
    local p = state.piece
    if not p then return end
    local cells = rotated(p.cells)
    for _, kick in ipairs({0, -1, 1, -2, 2}) do
      if fits(state, cells, p.x + kick, p.y) then
        p.cells, p.x = cells, p.x + kick
        V.sound(S, "rotate")
        return
      end
    end
  end

  local function drop(state)
    local p = state.piece
    if not p then return end
    while fits(state, p.cells, p.x, p.y + 1) do p.y = p.y + 1 end
    land(state)
  end

  -- The demo: for each new piece, the turn and place that leave the stack
  -- low, with few holes, even and with rows filled; then it moves there a
  -- step at a time and drops.
  local function plan(state)
    local p = state.piece
    local best
    local cells = p.cells
    for turns = 0, 3 do
      for x = -2, C do
        if fits(state, cells, x, p.y) then
          local y = p.y
          while fits(state, cells, x, y + 1) do y = y + 1 end
          local grid = {}
          for gy = 0, R - 1 do
            grid[gy] = {}
            for gx = 0, C - 1 do grid[gy][gx] = state.grid[gy][gx] end
          end
          for _, c in ipairs(cells) do if y + c[2] >= 0 then grid[y + c[2]][x + c[1]] = true end end
          local full, holes, total, bumps, last = 0, 0, 0, 0, nil
          for gy = 0, R - 1 do
            local n = 0
            for gx = 0, C - 1 do if grid[gy][gx] then n = n + 1 end end
            if n == C then full = full + 1 end
          end
          for gx = 0, C - 1 do
            local seen, h = false, 0
            for gy = 0, R - 1 do
              if grid[gy][gx] then
                if not seen then h = R - gy end
                seen = true
              elseif seen then
                holes = holes + 1
              end
            end
            total = total + h
            if last then bumps = bumps + math.abs(h - last) end
            last = h
          end
          -- the usual weights: low, few holes, even, rows filled
          local value = 0.76 * full - 0.51 * total - 0.36 * holes * 2 - 0.18 * bumps
          if not best or value > best.value then best = {value = value, turns = turns, x = x} end
        end
      end
      cells = rotated(cells)
    end
    state.plan = best or {turns = 0, x = p.x}
  end

  local function demoStep(state, dt)
    if not state.piece then return end
    state.think = (state.think or 0.5) - dt
    if state.think > 0 then return end
    state.think = 0.09
    if not state.plan then plan(state) end
    local plan_ = state.plan
    if plan_.turns > 0 then
      turn(state)
      plan_.turns = plan_.turns - 1
    elseif state.piece.x < plan_.x then
      move(state, 1)
    elseif state.piece.x > plan_.x then
      move(state, -1)
    else
      drop(state)
    end
  end

  local function drawCell(g, x, y, kind)
    local px, py = left0 + x * cell, top0 + y * cell
    local image = kind.image and V.image(S, kind.image)
    if image then
      g.image(image, px, py)
    else
      g.fill(px, py, cell, cell, S.colors.edge)
      g.fill(px + 1, py + 1, cell - 2, cell - 2, kind.color)
      g.fill(px + 3, py + 3, cell - 6, 2, "FFFFFF30")   -- the grain
      g.fill(px + 3, py + cell - 6, cell - 6, 2, "00000040")
    end
  end

  video.define(S.name, {
    size = S.size,
    folder = S.folder,   -- the pictures' and sounds' folder, when not the name's
    seconds = S.seconds + (S.grace or 2),
    images = V.images(S),

    load = function(state, options)
      state.demo = options.demo and true or nil
      state.grid = {}
      for y = 0, R - 1 do state.grid[y] = {} end
      state.score, state.lines, state.left, state.fall = 0, 0, S.seconds, 0
      state.lives = 0
      spawn(state)
    end,

    button = function(state, name, down)
      if not down or state.demo or state.ending or not state.piece then return end
      local action = V.action(S, name)
      if action == "left" then move(state, -1); state.repeatIn = 0.25
      elseif action == "right" then move(state, 1); state.repeatIn = 0.25
      elseif action == "rotate" then turn(state)
      elseif action == "drop" then drop(state) end
    end,

    update = function(state, dt)
      if state.ending then
        state.ending.age = state.ending.age + dt
        if state.ending.age > 2 then video.finish(state.score, {won = state.ending.won}) end
        return
      end
      state.left = state.left - dt
      if state.left <= 0 then
        state.ending = {won = false, age = 0}
        V.sound(S, "lose")
        return
      end
      if state.flash then
        state.flash = state.flash - dt
        if state.flash <= 0 then state.flash = nil end
      end
      if state.demo then demoStep(state, dt) end
      -- held left or right: again and again
      local dir = V.held(S, "left") and -1 or V.held(S, "right") and 1 or 0
      if dir ~= 0 and not state.demo then
        state.repeatIn = (state.repeatIn or 0.25) - dt
        if state.repeatIn <= 0 then move(state, dir); state.repeatIn = 0.07 end
      end
      local p = state.piece
      if not p then return end
      state.fall = state.fall + dt
      if state.fall >= step(state) then
        state.fall = 0
        if fits(state, p.cells, p.x, p.y + 1) then p.y = p.y + 1 else land(state) end
      end
    end,

    draw = function(state, g)
      g.clear(S.colors.back)
      local backdrop = V.image(S, "backdrop")
      if backdrop then g.image(backdrop, 0, 0) end
      g.fill(left0 - 4, top0 - 4, C * cell + 8, R * cell + 8, S.colors.edge)
      g.fill(left0, top0, C * cell, R * cell, S.colors.well)
      for x = 1, C - 1 do g.fill(left0 + x * cell, top0, 1, R * cell, S.colors.grid) end
      for y = 0, R - 1 do
        for x = 0, C - 1 do
          local k = state.grid[y][x]
          if k then drawCell(g, x, y, k) end
        end
      end
      local p = state.piece
      if p then
        for _, c in ipairs(p.cells) do
          if p.y + c[2] >= 0 then drawCell(g, p.x + c[1], p.y + c[2], p.kind) end
        end
      end
      if state.flash then g.fill(left0, top0, C * cell, R * cell, "FFFFFF30") end
      -- rows filled, of the goal
      g.text(state.lines .. "/" .. S.goal, left0 - 16, top0 + 10, {size = 26, align = "right", style = S.style})
      V.hud(S, g, state)
      if state.ending then V.drawEnd(S, g, state.ending.won, state.score) end
    end,
  })
end)
