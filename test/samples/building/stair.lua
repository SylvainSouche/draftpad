-- Building: a concrete stair, in millimeters: a section, with its bars,
-- its finishes and its railing, and the plan below, whose steps are
-- projected from the section. The rise and the run drive it; the nosings
-- share the pitch line evenly, so all the steps stay equal.
-- @impl 0f87-6b31-6c28-dd48
local STEPS = 16
local RISE, RUN = 2800, STEPS * 280
local WAIST, RAIL, SLAB, WIDTH = 160, 900, 200, 1100
local LANDING, COVER, FINISH = 1300, 30, 20
local PLAN = 2600 -- from the lower floor down to the plan

-- Making features -----------------------------------------------------------

-- What is hidden at the end: helpers, and the rules and sizes of details.
local aside = {}

-- All is made where it goes: it is solved once, at the end.
local function make(t)
  t.solve = false
  return dp.feature.create(t).id
end
local function hide(id)
  aside[#aside + 1] = id
  return id
end
local function layer(name) dp.layer.create{name = name} end
-- A point is kept with its place, to work out from it where others are.
local function node(x, y)
  local id = make{type = "point", anonymous = true, params = {x, y},
                  style = {point = "dot", size = 1}}
  return {id = id, x = x, y = y}
end
local function constrain(type, on, props, layer)
  local refs = {}
  for i, r in ipairs(on) do refs[i] = r.id or r end
  return make{type = type, refs = refs, props = props, layer = layer}
end
local function rule(type, ...) return hide(constrain(type, {...})) end
-- A size, as drawn: a dimension at x, y, or hidden without them.
local function size(type, on, value, x, y, more)
  local props = {value = value, leader = x and {x, y}}
  for k, v in pairs(more or {}) do props[k] = v end
  local id = constrain(type, on, props, x and "Dimensions")
  return x and id or hide(id)
end
local function dx(a, b, x, y) return size("dx", {a, b}, b.x - a.x, x, y) end
local function dy(a, b, x, y) return size("dy", {a, b}, b.y - a.y, x, y) end
local function line(a, b, style)
  return {id = make{type = "line", refs = {a.id, b.id}, style = style},
          a = a, b = b}
end
-- Points that only give their x, or their y, to others: see at.
local function across(x)
  local p = node(x, 0)
  rule("coincident", p, {frame = "x-axis"})
  return p
end
local function up(y)
  local p = node(0, y)
  rule("coincident", p, {frame = "y-axis"})
  return p
end
-- The point over v and level with h, as a view is projected from others.
local known = {}
local function at(v, h)
  local key = v.id .. " " .. h.id
  if not known[key] then
    known[key] = node(v.x, h.y)
    rule("vertical", v, known[key])
    rule("horizontal", h, known[key])
  end
  return known[key]
end
-- Lines from point to point; the lines.
local function path(style, ...)
  local points, lines = {...}, {}
  for i = 2, #points do
    lines[i - 1] = line(points[i - 1], points[i], style)
  end
  return lines
end
-- A box between two uprights and two levels.
local function box(style, v1, h1, v2, h2)
  local a, b, c, d = at(v1, h1), at(v2, h1), at(v2, h2), at(v1, h2)
  return path(style, a, b, c, d, a)
end
local function text(s, x, y)
  return make{type = "text", props = {text = s, position = {x, y}}}
end
-- An upright, or a level, at a distance from another one.
local function right(p, d, x, y)
  local q = across(p.x + d)
  if d > 0 then dx(p, q, x, y) else dx(q, p, x, y) end
  return q
end
local function above(p, d, x, y)
  local q = up(p.y + d)
  if d > 0 then dy(p, q, x, y) else dy(q, p, x, y) end
  return q
end
-- A point on a line, at a part of its length.
local function along(l, t)
  local p = node(l.a.x + (l.b.x - l.a.x) * t, l.a.y + (l.b.y - l.a.y) * t)
  hide(constrain("curveParameter", {p, l}, {value = t}))
  return p
end
-- Where a line from o along d (a unit) meets an edge: how far along it,
-- and where on the edge, as curveParameter has it.
local function meet(e, ox, oy, ux, uy)
  local hits = {}
  if not e.c then
    local ex, ey = e.b.x - e.a.x, e.b.y - e.a.y
    local den = ux * ey - uy * ex
    if math.abs(den) < 1e-9 then return hits end
    local wx, wy = e.a.x - ox, e.a.y - oy
    local t = (wx * uy - wy * ux) / den
    if t > 0 and t <= 1 then
      hits[1] = {s = (wx * ey - wy * ex) / den, t = t, e = e}
    end
    return hits
  end
  local wx, wy = e.c.x - ox, e.c.y - oy
  local mid, off = wx * ux + wy * uy, wx * uy - wy * ux
  if math.abs(off) >= e.r then return hits end
  local half = math.sqrt(e.r * e.r - off * off)
  for _, s in ipairs{mid - half, mid + half} do
    local x, y = ox + s * ux - e.c.x, oy + s * uy - e.c.y
    local a = math.atan(y, x)
    if not e.a then
      hits[#hits + 1] = {s = s, t = math.deg(a) % 360, e = e}
    else
      local from = math.atan(e.a.y - e.c.y, e.a.x - e.c.x)
      local to = math.atan(e.b.y - e.c.y, e.b.x - e.c.x)
      local turn = 2 * math.pi
      local t = ((a - from) % turn) / ((to - from) % turn)
      if t <= 1 then hits[#hits + 1] = {s = s, t = t, e = e} end
    end
  end
  return hits
end
-- Hatches what some edges enclose: each stroke keeps its place on them.
local function hatch(edges, step, degrees, style)
  local a = math.rad(degrees or 45)
  local ux, uy = math.cos(a), math.sin(a)
  local low, high = math.huge, -math.huge
  for _, e in ipairs(edges) do
    local r = e.c and e.r or 0
    for _, p in ipairs(e.c and {e.c} or {e.a, e.b}) do
      local n = p.y * ux - p.x * uy
      low, high = math.min(low, n - r), math.max(high, n + r)
    end
  end
  for k = math.floor(low / step), math.ceil(high / step) do
    local n = (k + 0.37) * step
    local hits = {}
    for _, e in ipairs(edges) do
      for _, h in ipairs(meet(e, -n * uy, n * ux, ux, uy)) do
        hits[#hits + 1] = h
      end
    end
    table.sort(hits, function(p, q) return p.s < q.s end)
    for i = 1, #hits - 1, 2 do
      local ends = {}
      for j = 0, 1 do
        local h = hits[i + j]
        ends[j + 1] = node(-n * uy + h.s * ux, n * ux + h.s * uy)
        hide(constrain("curveParameter", {ends[j + 1], h.e}, {value = h.t}))
      end
      line(ends[1], ends[2], style)
    end
  end
end
local PITCH = {line = "dash-dot", color = "#808080"}
local CONCRETE = {width = 2}
local BAR = {color = "#b03020", width = 2}
local THIN = {width = 0.5, color = "#808080"}
local WOOD = {color = "#a06010", width = 1.5}
local STEEL = {color = "#305880", width = 1.5}
local HIDDEN = {line = "dash", color = "#606060"}
local function note(type, refs, x, y)
  constrain(type, refs, {constraint = false, leader = {x, y}}, "Dimensions")
end

-- The concrete --------------------------------------------------------------

layer("Dimensions")
dp.layer.rename{layer = "Default", name = "Concrete"}
dp.layer.setCurrent{layer = "Concrete"}
local r, g = RISE / STEPS, RUN / STEPS
-- The pitch line, from the floor a tread before the first nosing to the
-- landing.
local Z, L = node(0, 0), node(RUN, RISE)
rule("coincident", Z, {frame = "origin"})
local pitch = line(Z, L, PITCH)
size("dx", {Z, L}, RUN, RUN / 2, -900)
size("dy", {Z, L}, RISE, -900, RISE / 2)
local nosing, inside, edges = {}, {}, {}
for i = 1, STEPS do
  nosing[i] = i < STEPS and along(pitch, i / STEPS) or L
end
inside[1] = node(g, 0)
rule("horizontal", Z, inside[1])
rule("vertical", inside[1], nosing[1])
for i = 1, STEPS do
  if i > 1 then inside[i] = at(nosing[i], nosing[i - 1]) end
  edges[#edges + 1] = line(inside[i], nosing[i], CONCRETE)
  if i > 1 then
    edges[#edges + 1] = line(nosing[i - 1], inside[i], CONCRETE)
  end
end
note("dy", {inside[3], nosing[3]}, 2.2 * g, 2.5 * r + 500)
note("dx", {nosing[5], inside[6]}, 5.5 * g, 5 * r + 420)
note("angle", {{frame = "x-axis"}, pitch}, 1500, 300)

-- The underside is parallel to the pitch, a waist from the inner corners.
local len = math.sqrt(RISE * RISE + RUN * RUN)
local drop = (r * RUN + WAIST * len) / RUN -- under the pitch line
local slope = RISE / RUN
local function under(y) return (y + drop) / slope end
local base, soffit = above(Z, -SLAB), above(L, -SLAB)
local wall = right(L, LANDING, RUN + LANDING / 2, RISE + 1500)
local S, T = node(under(-SLAB), -SLAB), node(under(RISE - SLAB), RISE - SLAB)
rule("horizontal", base, S)
rule("horizontal", soffit, T)
local belly = line(S, T, CONCRETE)
rule("parallel", belly, pitch)
size("distance", {inside[STEPS], belly}, WAIST, RUN + 100, RISE - 1000)
local before = right(Z, -700)
edges[#edges + 1] = belly
for _, l in ipairs(path(CONCRETE, L, at(wall, L), at(wall, soffit), T)) do
  edges[#edges + 1] = l
end
for _, l in ipairs(path(CONCRETE, inside[1], at(before, Z),
                        at(before, base), S)) do
  edges[#edges + 1] = l
end
note("dy", {at(wall, soffit), at(wall, L)}, RUN + LANDING + 700,
     RISE - SLAB / 2)

-- The wall that carries the landing.
layer("Walls")
local face = right(wall, 200)
local head = above(L, 1300)
local carrier = box(CONCRETE, wall, base, face, head)

-- The bars ------------------------------------------------------------------

layer("Reinforcement")
-- Along the underside, at their cover, and into both slabs.
local low1, low2 = above(base, COVER + 5), above(soffit, COVER + 5)
local lift = (COVER + 5) * len / RUN
local b1 = node((low1.y + drop - lift) / slope, low1.y)
local b2 = node((low2.y + drop - lift) / slope, low2.y)
rule("horizontal", low1, b1)
rule("horizontal", low2, b2)
local main = line(b1, b2, BAR)
rule("parallel", main, belly)
size("distance", {b1, belly}, COVER + 5)
local tail1 = line(at(right(before, COVER), low1), b1, BAR)
local tail2 = line(b2, at(right(face, -COVER), low2), BAR)
-- Over the landing, where the slab is held.
local top = above(L, -COVER - 5)
local hold = line(at(right(L, 60), top), at(right(face, -COVER), top),
                  BAR)
for _, b in ipairs{{main, 26}, {tail1, 5}, {tail2, 8}, {hold, 8}} do
  for i = 0, b[2] - 1 do
    local p = along(b[1], (i + 0.5) / b[2])
    dp.feature.style{ids = {p.id}, style = {point = "big-dot", size = 5,
                                            color = BAR.color}}
  end
end

-- The finishes: a board on each step, over its riser ------------------------

layer("Finishes")
local boards = {}
for i = 1, STEPS do
  local a = nosing[i]
  local up1 = above(a, FINISH)
  local front = right(a, -30)
  local stop = i < STEPS and inside[i + 1] or wall
  boards[i] = box(WOOD, front, a, stop, up1)
end
box(WOOD, before, Z, inside[1], above(Z, FINISH))

-- The railing ---------------------------------------------------------------

layer("Railing")
local a1 = node(nosing[1].x, nosing[1].y + RAIL)
rule("vertical", nosing[1], a1)
size("dy", {nosing[1], a1}, RAIL, -300, r + RAIL / 2)
local a2 = node(RUN, RISE + RAIL)
rule("vertical", L, a2)
local hand = line(a1, a2, STEEL)
rule("parallel", hand, pitch)
local lower = line(at(a1, above(a1, -60)), at(a2, above(a2, -60)), STEEL)
local guard = above(a2, 100)
path(STEEL, a2, at(a2, guard), at(wall, guard))
for i = 1, STEPS do -- a baluster in the middle of each tread, and between
  for _, t in ipairs{0.02, 0.5} do
    if i < STEPS then
      local tread = {id = edges[2 * i + 1].id, a = nosing[i],
                     b = inside[i + 1]}
      local foot = along(tread, t)
      local p = node(foot.x, a1.y - 60 + (foot.x - a1.x) * slope)
      rule("vertical", foot, p)
      rule("coincident", p, lower)
      line(foot, p, t < 0.5 and STEEL or THIN)
    end
  end
end
local deck = {id = edges[2 * STEPS + 1].id, a = L, b = at(wall, L)}
for i = 0, 8 do
  local foot = along(deck, i / 9 + 0.02)
  line(foot, at(foot, guard), i == 0 and STEEL or THIN)
end

-- The plan ------------------------------------------------------------------

layer("Plan")
local q1 = above(Z, -PLAN)
local q2 = above(q1, -WIDTH)
note("dy", {at(before, q2), at(before, q1)}, -1400, q1.y - WIDTH / 2)
for i = 1, STEPS do
  line(at(nosing[i], q2), at(nosing[i], q1), i > 9 and HIDDEN or CONCRETE)
end
line(at(before, q1), at(wall, q1), CONCRETE)
line(at(before, q2), at(wall, q2), CONCRETE)
local rim = above(q2, 70)
line(at(a1, rim), at(wall, rim), STEEL)
local solid = {box(CONCRETE, before, q1, face, above(q1, 200)),
               box(CONCRETE, wall, q2, face, q1)}
-- The way up, and where the flight is cut.
local walk = above(q1, -WIDTH / 2)
local tip = right(L, 250)
line(at(nosing[1], walk), at(tip, walk), PITCH)
for _, d in ipairs{-60, 60} do
  line(at(right(tip, -140), above(walk, d)), at(tip, walk), CONCRETE)
end
line(at(right(nosing[9], 60), q2), at(right(nosing[10], 60), q1), CONCRETE)
line(at(right(nosing[9], 120), q2), at(right(nosing[10], 120), q1), CONCRETE)

layer("Hatching")
hatch(edges, 110, 45, THIN)
hatch(carrier, 110, 135, THIN)
for _, s in ipairs(solid) do hatch(s, 110, 135, THIN) end

layer("Notes")
text("Section", RUN / 2 - 1100, RISE + 800)
text("Plan", RUN / 2, -PLAN + 450)
text("Up", g + 350, -PLAN - WIDTH / 2 + 120)
text("Concrete C25/30, bars B500B, cover 30 mm", 3900, -1250)
text("Main bars T12 every 150, T8 every 200 across", 3900, -1430)
text("Oak treads, 20 mm; steel railing", 3900, -1610)

dp.feature.hide{ids = aside, hidden = true}
