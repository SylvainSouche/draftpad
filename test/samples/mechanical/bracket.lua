-- Mechanical: a bearing bracket, in millimeters, in three views that are
-- projected from one another: the front, the side in section, and the
-- top. A line at 45 degrees carries the depths from the side to the top.
-- @impl 0f87-6b31-6c28-dd48
local WIDTH, DEPTH, BASE = 120, 80, 15 -- the base plate
local FOOT, PLATE = 76, 14 -- the upright: at its foot; its thickness
local HEIGHT, BOSS, SEAT, BORE = 75, 50, 36, 30 -- the bearing: its axis,
local LONG = 36                                 -- diameters, and length
local RIB, REACH = 10, 70
local HOLE, SINK, DEEP = 11, 18, 6 -- the bolts' holes, counterbored
local EDGE, NEAR, FAR = 18, 28, 64 -- where they are
local CORNER = 12
local GAP = 45 -- between the views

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
-- An arc around c, counterclockwise from a to b.
local function arc(c, a, b, style)
  local id = make{type = "arc", refs = {a.id, b.id}, params = {c.x, c.y},
                  style = style}
  rule("coincident", {feature = id, vertex = "center"}, c)
  return {id = id, c = c, a = a, b = b,
          r = math.sqrt((a.x - c.x) ^ 2 + (a.y - c.y) ^ 2)}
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
-- The point halfway between two others.
local function middle(p, q)
  local m = node((p.x + q.x) / 2, (p.y + q.y) / 2)
  rule("symmetric", p, q, m)
  return m
end
-- The ends of a circle: s is 1 for the right or the top one, -1 for the
-- other.
local function pole(c, s)
  local p = node(c.c.x, c.c.y + s * c.r)
  rule("coincident", p, c)
  rule("vertical", p, c.c)
  return p
end
local function side(c, s)
  local p = node(c.c.x + s * c.r, c.c.y)
  rule("coincident", p, c)
  rule("horizontal", p, c.c)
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
local AXIS = {line = "dash-dot", color = "#808080"}
local HIDDEN = {line = "dash", color = "#606060"}
local THIN = {width = 0.5, color = "#6080a0"}
local BRONZE = {color = "#a06010"}

-- The front view ------------------------------------------------------------

layer("Dimensions")
dp.layer.rename{layer = "Default", name = "Bracket"}
layer("Hidden lines")
layer("Centre lines")
layer("Bush")
dp.layer.setCurrent{layer = "Bracket"}
local function on(name) dp.layer.setCurrent{layer = name} end
local O = node(0, 0)
rule("coincident", O, {frame = "origin"})
local xr = across(WIDTH)
size("dx", {O, xr}, WIDTH, WIDTH / 2, -22)
local xm = middle(O, xr)
local base = above(O, BASE, -18, BASE / 2)
box(nil, O, O, xr, base)
local C = at(xm, above(O, HEIGHT, -34, HEIGHT / 2))
local boss = circle(C, BOSS / 2)
diameter(boss, 6, 118)
on("Bush")
local seat, bore = circle(C, SEAT / 2, BRONZE),
                   circle(C, BORE / 2, BRONZE)
diameter(seat, 118, 112)
diameter(bore, 124, 98)
on("Bracket")

-- The upright: tangent to the boss from its foot.
local mid = line(at(xm, O), at(xm, base), AXIS)
local f1 = across(xm.x - FOOT / 2)
local f2 = mirror(f1, mid, xm.x)
size("dx", {at(f1, base), at(f2, base)}, FOOT, xm.x, 6)
for _, f in ipairs{f1, f2} do
  local foot = at(f, base)
  local away = math.atan(foot.y - C.y, foot.x - C.x)
  local far = math.sqrt((foot.x - C.x) ^ 2 + (foot.y - C.y) ^ 2)
  local a = away + (f == f1 and -1 or 1) * math.acos(boss.r / far)
  local t = node(C.x + boss.r * math.cos(a), C.y + boss.r * math.sin(a))
  local edge, spoke = line(foot, t), line(C, t)
  hide(spoke.id)
  rule("coincident", t, boss)
  rule("orthogonal", edge, spoke)
end
local rib1 = across(xm.x - RIB / 2)
local rib2 = mirror(rib1, mid, xm.x)
for _, v in ipairs{rib1, rib2} do
  local t = node(v.x, C.y - math.sqrt(boss.r ^ 2 - RIB ^ 2 / 4))
  rule("coincident", t, boss)
  rule("vertical", v, t)
  line(at(v, base), t)
end
size("dx", {at(rib1, base), at(rib2, base)}, RIB, xm.x + 34, 32)

-- The bolts' holes, seen through the plate.
local bolts = {right(O, EDGE, EDGE / 2, -34)}
bolts[2] = mirror(bolts[1], mid, xm.x)
local sunk = above(base, -DEEP)
local walls = {} -- of each hole, then of its counterbore
on("Hidden lines")
for i, v in ipairs(bolts) do
  walls[i] = {}
  local l = line(at(v, O), at(v, base))
  hide(l.id)
  for k, d in ipairs{HOLE, SINK} do
    local a = right(v, -d / 2)
    walls[i][k] = {a, mirror(a, l, v.x)}
  end
  box(HIDDEN, walls[i][1][1], O, walls[i][1][2], sunk)
  box(HIDDEN, walls[i][2][1], sunk, walls[i][2][2], base)
end

-- The side view, cut through the middle -------------------------------------

on("Bracket")
local v0 = right(xr, GAP)
local vd = right(v0, DEPTH, v0.x + DEPTH / 2, -22)
local vp = right(v0, PLATE, v0.x - 14, 32)
local vl = right(v0, LONG, v0.x + LONG / 2, 114)
local vr = right(v0, REACH, v0.x + REACH / 2, -34)
local top, low = pole(boss, 1), pole(boss, -1)
local st, sl, bt, bl = pole(seat, 1), pole(seat, -1), pole(bore, 1),
                       pole(bore, -1)
local first = at(v0, O)
local cuts = {path(nil, first, at(vd, O), at(vd, base), at(vp, base),
                   at(vp, low), at(vl, low), at(vl, sl), at(v0, sl), first),
              box(nil, v0, st, vl, top)}
line(at(vl, low), at(vr, base)) -- the rib, which is not hatched
on("Bush")
local soft = {box(BRONZE, v0, bt, vl, st), box(BRONZE, v0, sl, vl, bl)}
line(at(v0, bl), at(v0, bt), BRONZE)
line(at(vl, bl), at(vl, bt), BRONZE)
on("Centre lines")
line(at(right(v0, -8), C), at(right(vl, 8), C), AXIS)

-- The top view --------------------------------------------------------------

local h0 = above(O, -GAP)
local corner = at(v0, h0)
local far = node(vd.x, h0.y - DEPTH)
rule("vertical", vd, far)
local turn = line(corner, far, THIN)
hide(constrain("angle", {{frame = "x-axis"}, turn}, {value = -45}))
-- The level of the top view for an upright of the side view.
local function level(v)
  local p = node(v.x, h0.y - (v.x - v0.x))
  rule("vertical", v, p)
  rule("coincident", p, turn)
  return p
end
local hp, hl, hr = level(vp), level(vl), level(vr)
local n1, n2 = level(right(v0, NEAR, v0.x + 44, 40)),
               level(right(v0, FAR, v0.x + 58, 52))

on("Bracket")
-- Round in front: a corner's radius is given once, on the left.
local xl, xe = right(O, CORNER), across(WIDTH - CORNER)
local round = up(far.y + CORNER)
local a1 = arc(at(xl, round), at(O, round), at(xl, far))
arc(at(xe, round), at(xe, far), at(xr, round))
constrain("length", {a1}, {constraint = false, leader = {-16, far.y - 8}},
          "Dimensions")
path(nil, at(O, round), at(O, h0), at(xr, h0), at(xr, round))
line(at(xl, far), at(xe, far))
box(nil, f1, hp, f2, h0)
box(nil, side(boss, -1), hl, side(boss, 1), hp)
box(nil, rib1, hr, rib2, hl)
for i, v in ipairs(bolts) do
  for j, h in ipairs{n1, n2} do
    local c = at(v, h)
    for k, w in ipairs(walls[i]) do
      -- As wide as in the front view.
      local hole = circle(c, (k == 1 and HOLE or SINK) / 2)
      rule("coincident", at(w[2], h), hole)
      if i == 2 and j == 2 then
        constrain("length", {hole},
                  {constraint = false, measure = "diameter",
                   leader = {WIDTH + 14, h.y + 22 - 34 * k}}, "Dimensions")
      end
    end
  end
end
on("Hidden lines")
for _, s in ipairs{-1, 1} do
  local v = side(bore, s)
  line(at(v, h0), at(v, hl), HIDDEN)
end
on("Centre lines")
line(at(xm, far), at(xm, above(C, 34)), AXIS)
line(at(right(xm, -34), C), at(right(xm, 34), C), AXIS)

layer("Hatching")
for _, c in ipairs(cuts) do hatch(c, 5, 45, THIN) end
for _, c in ipairs(soft) do hatch(c, 1.6, 135, BRONZE) end

layer("Notes")
text("Bracket: EN-GJL-250, cast", 60, -146)
text("Bush: CuSn8, pressed in, H7/r6", 60, -155)
text("4 bolts M10; machine the base and the boss's faces", 60, -164)
text("Section through the middle", v0.x + 40, -46)

dp.feature.hide{ids = aside, hidden = true}
