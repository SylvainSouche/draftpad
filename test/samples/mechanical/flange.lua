-- Mechanical: a flanged pipe joint, in millimeters: two weld neck flanges
-- with raised faces, their gasket and eight bolts. The front view, and a
-- section beside it whose heights are projected from the front: a
-- diameter changed on one changes both. A layer for each kind of part.
-- @impl 0f87-6b31-6c28-dd48
local OUTER, BOLTS, FACE, HUB = 160, 120, 100, 78 -- diameters
local PIPE, BORE, HOLE = 60, 50, 14
local COUNT = 8
local PLATE, NECK, RAISED = 18, 48, 2 -- thickness; total length; the face
local GASKET, STUB = 3, 30 -- its thickness; the pipe that shows
local SHANK, HEAD, FLATS, WASHER = 12, 8, 21, 24 -- the bolts
local SECTION = 200 -- from the front view to the joint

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
-- The mirror image of a point about an upright at x, or a level at y: a
-- line, or an axis of the frame.
local function mirror(p, about, x, y)
  local q = node(x and 2 * x - p.x or p.x, x and p.y or 2 * (y or 0) - p.y)
  rule("symmetric", p, q, about)
  return q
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
local AXIS = {line = "dash-dot", color = "#808080"}
local THIN = {width = 0.5, color = "#6080a0"}
local OTHER = {width = 0.5, color = "#a07050"}
local STEEL = {color = "#305880"}

-- The front view ------------------------------------------------------------

layer("Dimensions")
dp.layer.rename{layer = "Default", name = "Flanges"}
dp.layer.setCurrent{layer = "Flanges"}
local O = node(0, 0)
rule("coincident", O, {frame = "origin"})
local outer, bore = circle(O, OUTER / 2), circle(O, BORE / 2)
local pipe, hub = circle(O, PIPE / 2), circle(O, HUB / 2)
local bolts = circle(O, BOLTS / 2, AXIS)
diameter(outer, -90, 85)
diameter(bolts, -104, 58)
diameter(hub, -106, 20)
diameter(pipe, -106, -26)
diameter(bore, -98, -62)

layer("Centre lines")
local reach = up(OUTER / 2 + 10)
size("distance", {reach, O}, reach.y)
local left, right = across(-reach.y), across(reach.y)
dx(left, O)
dx(O, right)
line(left, right, AXIS)
line(mirror(reach, {frame = "x-axis"}), reach, AXIS)

-- The bolts seen from their nuts: hexagons on their circles.
layer("Bolts")
for i = 0, COUNT - 1 do
  local a = (i + 0.5) * 360 / COUNT
  local rad = math.rad(a)
  local c = node(BOLTS / 2 * math.cos(rad), BOLTS / 2 * math.sin(rad))
  hide(constrain("curveParameter", {c, bolts}, {value = a}))
  local washer, shank = circle(c, WASHER / 2, STEEL),
                        circle(c, SHANK / 2, STEEL)
  radius(shank)
  radius(washer)
  -- Its corners are on a circle that does not show.
  local around = circle(c, FLATS / 2)
  hide(around.id)
  radius(around)
  local first, last
  for k = 0, 6 do
    local b = math.rad(a + k * 60)
    local p = first
    if k < 6 then
      p = node(c.x + FLATS / 2 * math.cos(b), c.y + FLATS / 2 * math.sin(b))
      hide(constrain("curveParameter", {p, around},
                     {value = (a + k * 60) % 360}))
    end
    if last then line(last, p, STEEL) end
    first, last = first or p, p
  end
end

-- The section ---------------------------------------------------------------

-- The heights: the tops of the circles of the front view.
local function top(c)
  local p = node(0, c.r)
  rule("coincident", p, c)
  rule("vertical", O, p)
  return p
end
local yo, yb, yh, yp, yi = top(outer), top(bolts), top(hub), top(pipe),
                           top(bore)
local function near(y, d) -- a level beside another one
  local p = up(y.y + d)
  dy(d > 0 and y or p, d > 0 and p or y)
  return p
end
local yf = up(FACE / 2)
local h1, h2 = near(yb, HOLE / 2), near(yb, -HOLE / 2)

-- The uprights of one flange, from the joint; the other is its image.
local J = across(SECTION)
dx(O, J, SECTION / 2, -118)
local function after(p, d)
  local q = across(p.x + d)
  dx(p, q)
  return q
end
local g = after(J, GASKET / 2)
local x1 = across(g.x + RAISED)
local x2, x3 = across(g.x + PLATE), across(g.x + NECK)
local x4 = after(x3, STUB)
local bottom, above = at(J, mirror(reach, {frame = "x-axis"})), at(J, reach)
local joint = line(bottom, above, AXIS)

local down = {frame = "x-axis"}
local function image(p) return mirror(p, joint, SECTION) end
local halves = {{g = g, x1 = x1, x2 = x2, x3 = x3, x4 = x4}, {}}
for k, p in pairs(halves[1]) do halves[2][k] = p end
for _, k in ipairs{"g", "x1", "x2", "x3", "x4"} do
  halves[2][k] = image(halves[1][k])
end
local levels = {{yo = yo, yf = yf, yh = yh, yp = yp, yi = yi, h1 = h1,
                 h2 = h2, yb = yb}, {}}
for _, k in ipairs{"yo", "yf", "yh", "yp", "yi", "h1", "h2", "yb"} do
  levels[2][k] = mirror(levels[1][k], down)
end

dp.layer.setCurrent{layer = "Flanges"}
local cuts = {}
for i, v in ipairs(halves) do
  for _, h in ipairs(levels) do
    -- Over the bolt, then under it, down to the bore.
    cuts[#cuts + 1] = {i, box(nil, v.x1, h.h1, v.x2, h.yo)}
    local a = at(v.x1, h.h2)
    cuts[#cuts + 1] = {i, path(nil, a, at(v.x1, h.yf), at(v.g, h.yf),
      at(v.g, h.yi), at(v.x3, h.yi), at(v.x3, h.yp), at(v.x2, h.yh),
      at(v.x2, h.h2), a)}
  end
  -- The bore and the raised face, behind the cut.
  line(at(v.g, levels[1].yi), at(v.g, levels[2].yi))
end
layer("Pipes")
for i, v in ipairs(halves) do
  for _, h in ipairs(levels) do
    cuts[#cuts + 1] = {i + 2, box(nil, v.x3, h.yi, v.x4, h.yp)}
  end
end
layer("Gasket")
local RUBBER = {color = "#207040", width = 2}
local seals = {}
for _, h in ipairs(levels) do
  seals[#seals + 1] = box(RUBBER, halves[2].g, h.yi, halves[1].g, h.yf)
end

dp.layer.setCurrent{layer = "Bolts"}
local s1, w1 = near(yb, SHANK / 2), near(yb, WASHER / 2)
local n1, r1 = near(yb, FLATS / 2), near(yb, SHANK / 2 - 1)
local a1 = after(x2, 2.5)           -- the washer
local a2 = after(a1, HEAD)          -- the head, or the nut
local a3 = after(a2, 6)             -- the end of the bolt
local b1, b2 = image(a1), image(a2)
for _, up1 in ipairs{true, false} do
  local function lv(p)
    return up1 and p or mirror(p, down)
  end
  local mid = up1 and yb or levels[2].yb
  local function under(p)
    local q = node(0, 2 * mid.y - p.y)
    rule("coincident", q, {frame = "y-axis"})
    size("dy", {q, p}, p.y - q.y)
    return q
  end
  local s, w, n, r = lv(s1), lv(w1), lv(n1), lv(r1)
  local t, wu, nu, ru = under(s), under(w), under(n), under(r)
  local other = halves[2].x2
  box(STEEL, x2, wu, a1, w)           -- washers
  box(STEEL, b1, wu, other, w)
  box(STEEL, a1, nu, a2, n)           -- the nut
  box(STEEL, b2, nu, b1, n)           -- the head
  line(at(b1, s), at(x2, s), STEEL)   -- the shank
  line(at(b1, t), at(x2, t), STEEL)
  path(STEEL, at(a2, s), at(a3, r), at(a3, ru), at(a2, t))
  line(at(a2, r), at(a3, r), THIN)    -- its thread
  line(at(a2, ru), at(a3, ru), THIN)
  line(at(a1, mid), at(a2, mid), THIN)
  line(at(b2, mid), at(b1, mid), THIN)
  local e1, e2 = after(a3, 5), mirror(after(a2, 4), joint, SECTION)
  line(at(e2, mid), at(e1, mid), AXIS)
end
dp.layer.setCurrent{layer = "Centre lines"}
line(at(after(halves[1].x4, 8), O), at(mirror(after(halves[1].x4, 8), joint,
                                             SECTION), O), AXIS)

layer("Hatching")
for _, c in ipairs(cuts) do
  hatch(c[2], c[1] > 2 and 3 or 5, c[1] % 2 == 1 and 45 or 135,
        c[1] % 2 == 1 and THIN or OTHER)
end
for _, s in ipairs(seals) do hatch(s, 1.5, 45, RUBBER) end

-- The dimensions of the section, on its outline.
local f = halves[1]
size("dx", {at(f.g, yo), at(x2, yo)}, PLATE, SECTION + 10, 100)
size("dx", {at(f.g, levels[2].yi), at(x3, levels[2].yi)}, NECK,
     SECTION + 25, -100)
dx(at(f.g, yo), at(x1, yo), SECTION - 22, 92)
size("dy", {levels[2].yf, yf}, FACE, SECTION - 70, 0)

layer("Notes")
text("Weld neck flanges, P265GH", SECTION, -148)
text("Gasket: fibre, 3 mm", SECTION - 62, 70)
text("8 bolts M12 x 60, class 8.8, with washers", SECTION, -128)
text("Tighten crosswise, in three passes, to 80 Nm", SECTION, -138)
text("Section A-A", SECTION, 118)
text("Front view", 0, 108)

dp.feature.hide{ids = aside, hidden = true}
