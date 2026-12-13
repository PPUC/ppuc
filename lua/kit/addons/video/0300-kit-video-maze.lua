-- kit.video.maze: gold in a canyon maze, coyotes about (0200-kit-video.lua).
--
-- A maze of canyons, new each game (a maze carved by chance, with a few
-- walls more taken out for loops), gold lying in every passage. The
-- prospector walks on by himself, a cell at a time; "left" and "right" turn
-- him to his own left or right at the next place where that way is open
-- (two buttons are enough), "back" turns him round, "dynamite" drops a
-- stick where he stands: a coyote that comes near it when it goes off lies
-- stunned for a while. Coyotes hunt him, cell by cell, now and then
-- wandering; one that catches him costs a life. All the gold picked up
-- wins; the lives gone or the time end it. Each nugget is worth its points.
--
-- The skin (with its defaults):
--   name                      the video mode's name (required)
--   size = {640, 360}
--   columns = 25, rows = 13   the maze in cells (odd numbers)
--   loops = 0.12              of the walls between passages, taken out
--   seconds = 90, lives = 3
--   step = 0.15, coyoteStep = {0.24, 0.17}   seconds a cell; the coyotes'
--                             at first and with the last gold
--   coyotes = 3, wander = 0.25   how often a coyote goes its own way
--   dynamite = {sticks = 3, fuse = 1.2, reach = 2, stun = 4}
--   points = 1
--   controls = {left = {"left"}, right = {"right"}, back = {"lockbar"},
--               dynamite = {"launch"}}
--   colors = {rock, ground, gold, prospector, hat, coyote, stunned, stick,
--             blast, hud, life, time, timeLow}
--   images = {backdrop, gold, prospector, coyote (two cells: hunting,
--             stunned), stick}
--   sounds = {gold, turn, fuse, blast, caught, win, lose}
--   texts = {win, lose}, style = "notice"
--   (started with {demo = true} the game plays itself)

local defaults = {
  grace = 4,   -- seconds past the time for the end's picture, before the engine's limit
  size = {640, 360}, columns = 25, rows = 13, loops = 0.12,
  seconds = 90, lives = 3, step = 0.15, coyoteStep = {0.24, 0.17},
  coyotes = 3, wander = 0.25,
  dynamite = {sticks = 3, fuse = 1.2, reach = 2, stun = 4},
  points = 1,
  controls = {left = {"left"}, right = {"right"}, back = {"lockbar"}, dynamite = {"launch"}},
  colors = {rock = "7A3E20", ground = "D8B070", gold = "F0C030", prospector = "3A5A8A", hat = "4A3020",
            coyote = "A07850", stunned = "706050", stick = "C03020", blast = "FFD060", hud = "00000080",
            life = "E8C080", time = "E0C040", timeLow = "FF3030"},
  images = {}, sounds = {},
  texts = {win = "STRUCK IT RICH", lose = "COYOTE DINNER"},
  style = "notice",
}

-- the directions, clockwise: up, right, down, left
local DX = {0, 1, 0, -1}
local DY = {-1, 0, 1, 0}

kit.video.register("maze", defaults, function(S)
  local W, H = S.size[1], S.size[2]
  local V = kit.video
  local MC, MR = S.columns, S.rows
  local CS = math.floor(math.min(W / MC, (H - 32) / MR))
  local OX = math.floor((W - MC * CS) / 2)
  local OY = math.floor((H - 32 - MR * CS) / 2)

  local function k(x, y) return y * MC + x end

  -- a maze carved by chance from the cell (1, 1), every second cell a room
  local function carve(state)
    local open = {}
    local stack = {{1, 1}}
    open[k(1, 1)] = true
    while #stack > 0 do
      local c = stack[#stack]
      local ways = {}
      for d = 1, 4 do
        local nx, ny = c[1] + DX[d] * 2, c[2] + DY[d] * 2
        if nx > 0 and ny > 0 and nx < MC - 1 and ny < MR - 1 and not open[k(nx, ny)] then ways[#ways + 1] = d end
      end
      if #ways == 0 then
        table.remove(stack)
      else
        local d = ways[math.random(#ways)]
        open[k(c[1] + DX[d], c[2] + DY[d])] = true
        open[k(c[1] + DX[d] * 2, c[2] + DY[d] * 2)] = true
        stack[#stack + 1] = {c[1] + DX[d] * 2, c[2] + DY[d] * 2}
      end
    end
    -- loops: walls between two passages taken out
    for y = 1, MR - 2 do
      for x = 1, MC - 2 do
        if not open[k(x, y)] and math.random() < S.loops then
          local across = (open[k(x - 1, y)] and open[k(x + 1, y)]) or (open[k(x, y - 1)] and open[k(x, y + 1)])
          if across then open[k(x, y)] = true end
        end
      end
    end
    state.open = open
  end

  local function isOpen(state, x, y) return state.open[k(x, y)] == true end

  local function place(state)
    state.me = {x = 1, y = 1, px = 1, py = 1, t = 1, dir = 2}
    state.turn = 0
    state.coyotes = {}
    local spots = {{MC - 2, MR - 2}, {MC - 2, 1}, {1, MR - 2}, {math.floor(MC / 2) | 1, math.floor(MR / 2) | 1}}
    for i = 1, S.coyotes do
      local s = spots[(i - 1) % #spots + 1]
      local x, y = s[1], s[2]
      if not isOpen(state, x, y) then x, y = MC - 2, MR - 2 end
      state.coyotes[i] = {x = x, y = y, px = x, py = y, t = 1, dir = 4, stunned = 0}
    end
    state.wait = 1.0
  end

  local function arrive(e) e.px, e.py, e.t = e.x, e.y, 0 end

  -- The demo: the shortest way to gold whose cells are not near a coyote; it
  -- drops dynamite when one comes close.
  local function demo(state)
    local me = state.me
    local danger = {}
    for _, c in ipairs(state.coyotes) do
      if c.stunned <= 0 then
        for dy = -2, 2 do for dx = -2, 2 do
          if math.abs(dx) + math.abs(dy) <= 2 then danger[k(c.x + dx, c.y + dy)] = true end
        end end
        if math.abs(c.x - me.x) + math.abs(c.y - me.y) <= 3 and state.sticks > 0 and not state.stick then
          state.stick = {x = me.x, y = me.y, fuse = S.dynamite.fuse}
          state.sticks = state.sticks - 1
          V.sound(S, "fuse")
        end
      end
    end
    local function search(avoid)
      local from, queue, i = {[k(me.x, me.y)] = 0}, {{me.x, me.y}}, 1
      while queue[i] do
        local c = queue[i]
        i = i + 1
        for d = 1, 4 do
          local nx, ny = c[1] + DX[d], c[2] + DY[d]
          if isOpen(state, nx, ny) and from[k(nx, ny)] == nil and not (avoid and danger[k(nx, ny)]) then
            local first = from[k(c[1], c[2])] == 0 and d or from[k(c[1], c[2])]
            from[k(nx, ny)] = first
            if state.gold[k(nx, ny)] then return first end
            queue[#queue + 1] = {nx, ny}
          end
        end
      end
    end
    local want = search(true) or search(false)
    if want then
      local r = (want - me.dir) % 4
      state.turn = r == 1 and 1 or r == 3 and -1 or r == 2 and 2 or 0
    end
  end

  -- At a cell: the turn asked for, if that way is open; else on, if open.
  local function walk(state)
    local me = state.me
    if state.demo then demo(state) end
    if state.turn ~= 0 then
      local d = state.turn == 2 and (me.dir + 1) % 4 + 1 or (me.dir - 1 + state.turn) % 4 + 1
      if isOpen(state, me.x + DX[d], me.y + DY[d]) then
        me.dir = d
        state.turn = 0
        V.sound(S, "turn")
      end
    end
    if isOpen(state, me.x + DX[me.dir], me.y + DY[me.dir]) then
      arrive(me)
      me.x, me.y = me.x + DX[me.dir], me.y + DY[me.dir]
    end
  end

  local function hunt(state, c)
    if c.stunned > 0 then return end
    local ways = {}
    for d = 1, 4 do
      if isOpen(state, c.x + DX[d], c.y + DY[d]) and (d - c.dir) % 4 ~= 2 then ways[#ways + 1] = d end
    end
    if #ways == 0 then ways = {(c.dir + 1) % 4 + 1} end
    local d
    if math.random() < S.wander then
      d = ways[math.random(#ways)]
    else
      local best
      for _, w in ipairs(ways) do
        local dist = math.abs(c.x + DX[w] - state.me.x) + math.abs(c.y + DY[w] - state.me.y)
        if not best or dist < best then best, d = dist, w end
      end
    end
    c.dir = d
    arrive(c)
    c.x, c.y = c.x + DX[d], c.y + DY[d]
  end

  local function caught(state)
    state.lives = state.lives - 1
    V.sound(S, "caught")
    if state.lives <= 0 then
      state.ending = {won = false, age = 0}
      V.sound(S, "lose")
    else
      place(state)
    end
  end

  local function at(e)   -- where it is drawn, between its last cell and this one
    local t = math.min(1, e.t)
    return OX + (e.px + (e.x - e.px) * t) * CS, OY + (e.py + (e.y - e.py) * t) * CS
  end

  video.define(S.name, {
    size = S.size,
    folder = S.folder,   -- the pictures' and sounds' folder, when not the name's
    seconds = S.seconds + (S.grace or 2),
    images = V.images(S),

    load = function(state, options)
      state.demo = options.demo and true or nil
      state.score, state.lives, state.left = 0, S.lives, S.seconds
      state.sticks = S.dynamite.sticks
      carve(state)
      state.gold, state.goldLeft, state.goldAll = {}, 0, 0
      for y = 0, MR - 1 do
        for x = 0, MC - 1 do
          if isOpen(state, x, y) and not (x == 1 and y == 1) then
            state.gold[k(x, y)] = true
            state.goldLeft = state.goldLeft + 1
          end
        end
      end
      state.goldAll = state.goldLeft
      place(state)
      state.meClock, state.coyoteClock = 0, 0
    end,

    button = function(state, name, down)
      if not down or state.demo or state.ending then return end
      local action = V.action(S, name)
      if action == "left" then state.turn = -1
      elseif action == "right" then state.turn = 1
      elseif action == "back" then state.turn = 2
      elseif action == "dynamite" and state.sticks > 0 and not state.stick then
        state.stick = {x = state.me.x, y = state.me.y, fuse = S.dynamite.fuse}
        state.sticks = state.sticks - 1
        V.sound(S, "fuse")
      end
    end,

    update = function(state, dt)
      if state.blast then
        state.blast.age = state.blast.age + dt
        if state.blast.age > 0.4 then state.blast = nil end
      end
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
      if state.wait > 0 then
        state.wait = state.wait - dt
        return
      end
      -- the stick of dynamite
      local st = state.stick
      if st then
        st.fuse = st.fuse - dt
        if st.fuse <= 0 then
          for _, c in ipairs(state.coyotes) do
            if math.abs(c.x - st.x) + math.abs(c.y - st.y) <= S.dynamite.reach then c.stunned = S.dynamite.stun end
          end
          state.blast = {x = st.x, y = st.y, age = 0}
          state.stick = nil
          V.sound(S, "blast")
        end
      end
      -- the prospector
      local me = state.me
      me.t = me.t + dt / S.step
      state.meClock = state.meClock + dt
      if state.meClock >= S.step then
        state.meClock = state.meClock - S.step
        if state.gold[k(me.x, me.y)] then
          state.gold[k(me.x, me.y)] = nil
          state.goldLeft = state.goldLeft - 1
          state.score = state.score + S.points
          V.sound(S, "gold")
          if state.goldLeft == 0 then
            state.ending = {won = true, age = 0}
            V.sound(S, "win")
            return
          end
        end
        walk(state)
      end
      -- the coyotes
      local found = 1 - state.goldLeft / math.max(1, state.goldAll)
      local cstep = S.coyoteStep[1] + (S.coyoteStep[2] - S.coyoteStep[1]) * found
      state.coyoteClock = state.coyoteClock + dt
      local moveNow = state.coyoteClock >= cstep
      if moveNow then state.coyoteClock = state.coyoteClock - cstep end
      for _, c in ipairs(state.coyotes) do
        c.stunned = math.max(0, c.stunned - dt)
        c.t = c.t + dt / cstep
        if moveNow then hunt(state, c) end
        if c.stunned <= 0 then
          local mx, my = at(me)
          local cx, cy = at(c)
          if math.abs(mx - cx) < CS * 0.6 and math.abs(my - cy) < CS * 0.6 then return caught(state) end
        end
      end
    end,

    draw = function(state, g)
      local c = S.colors
      g.clear(c.rock)
      local backdrop = V.image(S, "backdrop")
      if backdrop then g.image(backdrop, 0, 0) end
      for y = 0, MR - 1 do
        for x = 0, MC - 1 do
          if isOpen(state, x, y) then
            g.fill(OX + x * CS, OY + y * CS, CS, CS, c.ground)
          elseif not backdrop then
            g.fill(OX + x * CS + 2, OY + y * CS + 2, CS - 4, 3, "FFFFFF18")   -- the rock's light edge
          end
        end
      end
      local goldImage = V.image(S, "gold")
      for key in pairs(state.gold) do
        local x, y = OX + (key % MC) * CS + CS / 2, OY + math.floor(key / MC) * CS + CS / 2
        if goldImage then g.image(goldImage, x, y, {anchor = "center"})
        else g.circle(x, y, CS / 7, c.gold, true) end
      end
      if state.stick then
        local x, y = OX + state.stick.x * CS + CS / 2, OY + state.stick.y * CS + CS / 2
        local image = V.image(S, "stick")
        if image then g.image(image, x, y, {anchor = "center"}) else
          g.fill(x - 3, y - 8, 6, 14, c.stick)
          if math.floor(state.stick.fuse * 10) % 2 == 0 then g.circle(x, y - 10, 3, c.blast, true) end
        end
      end
      if state.blast then
        g.blend("add")
        g.circle(OX + state.blast.x * CS + CS / 2, OY + state.blast.y * CS + CS / 2,
                 CS * (0.5 + state.blast.age * 6), c.blast, true)
        g.blend("normal")
      end
      for _, co in ipairs(state.coyotes) do
        local x, y = at(co)
        local image = V.image(S, "coyote")
        if image then
          g.image(image, x + CS / 2, y + CS / 2, {anchor = "center", frame = co.stunned > 0 and 2 or 1,
                                                  flip = co.dir == 4})
        else
          local col = co.stunned > 0 and c.stunned or c.coyote
          g.fill(x + 3, y + CS * 0.35, CS - 6, CS * 0.4, col)
          g.fill(x + (co.dir == 4 and 1 or CS - 9), y + CS * 0.2, 8, 8, col)
          if co.stunned > 0 then g.text("*", x + CS / 2, y - 6, {size = 16, align = "center", style = S.style}) end
        end
      end
      local x, y = at(state.me)
      local image = V.image(S, "prospector")
      if image then
        g.image(image, x + CS / 2, y + CS / 2, {anchor = "center", flip = state.me.dir == 4})
      else
        g.fill(x + CS * 0.3, y + CS * 0.3, CS * 0.4, CS * 0.6, c.prospector)
        g.circle(x + CS / 2, y + CS * 0.25, CS * 0.16, "E8C090", true)
        g.fill(x + CS * 0.2, y + CS * 0.08, CS * 0.6, 3, c.hat)
      end
      -- sticks left
      for i = 1, state.sticks do g.fill(W - 70 - i * 10, H - 24, 6, 14, c.stick) end
      V.hud(S, g, state)
      if state.ending then V.drawEnd(S, g, state.ending.won, state.score) end
    end,
  })
end)
