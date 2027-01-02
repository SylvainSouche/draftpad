-- Civil engineering: a cantilever retaining wall, in meters: its section,
-- with the bars, the drain and the ground on both sides, and an elevation
-- of a panel whose levels are projected from the section.
-- @impl 0f87-6b31-6c28-dd48
dp.document.setUnit{unit = "m"}
local HEIGHT, CREST, STEM = 5.0, 0.30, 0.55 -- of the stem: top, bottom
local BASE, THICK, TOE = 3.60, 0.50, 0.90
local KEY, COVER, FILL = 0.40, 0.05, 10 -- the backfill's slope: degrees
local FRONT = 0.60 -- the ground over the toe
local PANEL, APART = 6.0, 7.0 -- the elevation: its length, how far it is
local GRAVEL, PIPE, RAIL = 0.40, 0.16, 1.10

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
local function radius(c, x, y) return size("length", {c}, c.r, x, y) end
local function diameter(c, x, y)
  return size("length", {c}, 2 * c.r, x, y, {measure = "diameter"})
end
local function line(a, b, style)
  return {id = make{type = "line", refs = {a.id, b.id}, style = style},
          a = a, b = b}
end
local function circle(c, r, style)
  local id = make{type = "circle", refs = {c.id}, params = {r},
                  style = style}
  return {id = id, c = c, r = r}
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
local CONCRETE = {width = 2}
local BAR = {color = "#b03020", width = 1.5}
local SOIL = {color = "#7a5a30", line = "dash-dot"}
local WATER = {color = "#1f6fd0"}
local THIN = {width = 0.5, color = "#808080"}
local STEEL = {color = "#305880"}
local function on(name) dp.layer.setCurrent{layer = name} end

-- The concrete --------------------------------------------------------------

layer("Dimensions")
dp.layer.rename{layer = "Default", name = "Concrete"}
on("Concrete")
local O = node(0, 0)
rule("coincident", O, {frame = "origin"})
local toe = right(O, TOE, TOE / 2, -1.2)
local back = right(toe, STEM, TOE + STEM / 2, -1.2)
local heel = right(O, BASE, BASE / 2, -1.7)
local key = right(back, -KEY, back.x - KEY / 2, -0.85)
local top = above(O, THICK, -0.9, THICK / 2)
local crest = above(top, HEIGHT, -2.1, THICK + HEIGHT / 2)
local deep = above(O, -KEY, -0.9, -KEY / 2)
local lip = right(back, -CREST)
local corner = at(O, O)
local concrete = path(CONCRETE, corner, at(key, O), at(key, deep),
  at(back, deep), at(back, O), at(heel, O), at(heel, top), at(back, top),
  at(back, crest), at(lip, crest), at(toe, top), at(O, top), corner)
local face = concrete[10]
constrain("length", {concrete[9]},
          {constraint = false, leader = {lip.x + CREST / 2, 7.0}},
          "Dimensions")

layer("Blinding")
local bed, side1, side2 = above(O, -0.1), right(O, -0.1), right(heel, 0.1)
local lean = {box(THIN, side1, bed, key, O), box(THIN, back, bed, side2, O),
              box(THIN, key, above(deep, -0.1), back, deep)}

-- The bars ------------------------------------------------------------------

layer("Reinforcement")
local c = COVER
local s1, s2 = right(toe, c), right(back, -c)
local low, high = above(O, c), above(crest, -c)
local flat = above(top, -c)
local end1, end2 = right(O, c), right(heel, -c)
local foot = above(deep, c)
local bars = {
  path(BAR, at(s2, high), at(s2, low), at(s1, low)),            -- mark 1
  path(BAR, at(right(lip, c), high), at(s1, flat), at(s1, low)), -- mark 2
  path(BAR, at(end1, low), at(end1, flat), at(end2, flat),
       at(end2, low)),                                          -- mark 3
  path(BAR, at(s1, low), at(end1, low)),                        -- mark 4
  path(BAR, at(s2, low), at(end2, low)),
  path(BAR, at(right(key, c), flat), at(right(key, c), foot),
       at(s2, foot), at(s2, low)),                              -- mark 5
}
-- The bars across, seen from their ends, tied along the first ones.
for _, b in ipairs{{1, 1, 22}, {2, 1, 18}, {3, 2, 14}, {4, 1, 4},
                   {5, 1, 9}, {6, 2, 2}} do
  local l, n = bars[b[1]][b[2]], b[3]
  for i = 0, n do
    local p = along(l, (i + 0.5) / (n + 1))
    dp.feature.style{ids = {p.id}, style = {point = "big-dot", size = 5,
                                            color = BAR.color}}
  end
end

-- The drain -----------------------------------------------------------------

layer("Drainage")
local g2 = right(back, GRAVEL, back.x + GRAVEL / 2, 6.5)
local roof = above(crest, -0.6)
local gravel = box(WATER, back, top, g2, roof)
local pipe = circle(at(right(back, GRAVEL / 2), above(top, 0.15)), PIPE / 2,
                    WATER)
diameter(pipe, 3.2, 1.0)
-- A weep hole through the stem, just over the ground in front.
local w1 = above(top, FRONT + 0.15)
local w2 = above(w1, 0.08)
local holes = {}
for i, w in ipairs{w1, w2} do
  local t = (w.y - THICK) / HEIGHT
  holes[i] = node(TOE + (STEM - CREST) * t, w.y)
  rule("horizontal", w, holes[i])
  rule("coincident", holes[i], face)
  line(holes[i], at(back, w), WATER)
end

-- The ground ----------------------------------------------------------------

layer("Ground")
local far = right(O, 5.6)
local ground = above(crest, -0.15)
local slope = math.tan(math.rad(FILL))
local behind = node(far.x, ground.y + (far.x - back.x) * slope)
rule("vertical", far, behind)
local fill = line(at(back, ground), behind, SOIL)
constrain("angle", {line(at(back, ground), at(far, ground), THIN), fill},
          {value = FILL, leader = {4.9, 5.65}}, "Dimensions")
local before = right(O, -1.6)
local front = above(top, FRONT, -1.9, THICK + FRONT / 2)
local meet1 = node(TOE + (STEM - CREST) * FRONT / HEIGHT, front.y)
rule("horizontal", front, meet1)
rule("coincident", meet1, face)
line(at(before, front), meet1, SOIL)
-- The cut that was dug for it, and filled again.
path({color = "#7a5a30", line = "dot"}, at(right(heel, 0.4), bed),
     at(far, above(bed, 1.8)))
path({color = "#7a5a30", line = "dot"}, at(side2, bed),
     at(right(heel, 0.4), bed))

-- The guard rail ------------------------------------------------------------

layer("Guard rail")
local p1, p2 = right(back, -0.18), right(back, -0.12)
local hand = above(crest, RAIL, 0.4, crest.y + RAIL / 2)
local middle1, middle2 = above(crest, 0.36), above(crest, 0.73)
local plate = above(crest, 0.02)
box(STEEL, p1, plate, p2, hand)
box(STEEL, right(back, -0.25), crest, right(back, -0.05), plate)

-- The elevation of a panel --------------------------------------------------

layer("Elevation")
local e1 = right(O, APART)
local e2 = right(e1, PANEL, APART + PANEL / 2, -1.2)
local HIDDEN = {line = "dash", color = "#606060"}
box(HIDDEN, e1, O, e2, top)
local wall = box(CONCRETE, e1, top, e2, crest)
line(at(right(e1, -0.4), front), at(right(e2, 0.4), front), SOIL)
local g1, g3 = right(e1, 0.02), right(e2, -0.02)
line(at(g1, top), at(g1, crest), THIN) -- the joints with the next ones
line(at(g3, top), at(g3, crest), THIN)
on("Reinforcement")
local sill, lintel = line(at(e1, low), at(e2, low), BAR), wall[3]
local DASHED = {color = BAR.color, width = 1, line = "dash"}
local half = above(top, HEIGHT / 2)
local stop = line(at(e2, half), at(e1, half))
hide(stop.id)
for i = 0, 19 do -- every other bar stops halfway up
  local t = (i + 0.5) / 20
  line(along(sill, t), along(i % 2 == 0 and lintel or stop, 1 - t), DASHED)
end
for i = 0, 15 do
  local t = (i + 0.5) / 16
  line(along(wall[4], 1 - t), along(wall[2], t),
       {color = BAR.color, width = 0.5, line = "dash"})
end
on("Drainage")
for i = 0, 3 do
  local base = line(at(e1, w1), at(e2, w1))
  hide(base.id)
  radius(circle(along(base, (i + 0.5) / 4), 0.04, WATER))
end
local run = above(top, 0.15)
line(at(e1, run), at(e2, run), {color = WATER.color, line = "dash"})
on("Guard rail")
local rails = {}
for i, h in ipairs{middle1, middle2, hand} do
  rails[i] = line(at(e1, h), at(e2, h), STEEL)
end
for i = 0, 4 do
  line(along(lintel, (i + 0.5) / 5), along(rails[3], 1 - (i + 0.5) / 5),
       STEEL)
end

layer("Hatching")
hatch(concrete, 0.16, 45, THIN)
for _, l in ipairs(lean) do hatch(l, 0.05, 135, THIN) end
local stones = {table.unpack(gravel)}
stones[5] = pipe
hatch(stones, 0.11, 135, {width = 0.5, color = WATER.color})

layer("Notes")
text("Section", 1.8, 8.2)
text("Elevation of a panel, from the front", APART + PANEL / 2, 8.2)
text("Backfill: granular, in layers of 0.30", 4.0, 4.6)
text("Gravel, in a geotextile", 3.1, 2.4)
text("Drain, 160 mm", 4.0, 1.4)
text("Weep holes every 1.50", -0.5, 1.9)
text("1: T16 every 0.15    2: T12 every 0.20    3: T16 every 0.15", 3.4, -2.4)
text("4: T12 every 0.20    5: T12 every 0.20    across: T10 every 0.25",
     3.4, -2.8)
text("Concrete C30/37, bars B500B, cover 50 mm", 3.4, -3.2)

dp.feature.hide{ids = aside, hidden = true}
