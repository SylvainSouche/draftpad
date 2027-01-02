-- Mechanical: a gear on its shaft, in millimeters: seats of given
-- diameters and lengths, a thread and two keyways, with the two bearings
-- that carry it, in half section. On the right, the sections of the
-- keyways, on the axis of the shaft; below, a key from above.
-- @impl 0f87-6b31-6c28-dd48
local SEATS = { -- diameter, length
  {25, 30}, {30, 18}, {40, 62}, {30, 18}, {20, 40},
}
local CHAMFER = 1.5
local KEY = {from = 13, length = 36, width = 12, depth = 5, over = 3.3}
local END_KEY = {from = 6, length = 18, width = 8, depth = 4}
local THREAD = 28 -- its length
local BEARING = {width = 16, outer = 62, race = 5.5, ball = 9.5}
local GEAR = {outer = 108, root = 98, rim = 84, hub = 60, web = 12,
              hubWidth = 50, width = 38}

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
local OTHER = {width = 0.5, color = "#a07050"}
local RINGS = {color = "#207040"}
local TEETH = {color = "#904020"}
local KEYS = {color = "#7030a0"}

-- The shaft -----------------------------------------------------------------

layer("Dimensions")
dp.layer.rename{layer = "Default", name = "Shaft"}
dp.layer.setCurrent{layer = "Shaft"}
local O = node(0, 0)
rule("coincident", O, {frame = "origin"})
local down = {frame = "x-axis"}

-- The shoulders, then the half diameters, each with its image below.
local shoulder = {[0] = O}
for i, s in ipairs(SEATS) do
  local from = shoulder[i - 1]
  shoulder[i] = right(from, s[2], from.x + s[2] / 2, -80)
end
local tail = shoulder[#SEATS]
constrain("dx", {O, tail}, {constraint = false, leader = {tail.x / 2, -92}},
          "Dimensions")
local radii = {}
for i, s in ipairs(SEATS) do
  local hi = up(s[1] / 2)
  local lo = mirror(hi, down)
  radii[i] = {hi, lo}
  -- Written on the seat, but for the wide one, which has its gear.
  local x = (shoulder[i - 1].x + shoulder[i].x) / 2
  size("dy", {at(shoulder[i], lo), at(shoulder[i], hi)}, s[1],
       ({-22, -36, x, 146, 186})[i], 0)
end
local c1, c2 = right(O, CHAMFER), right(tail, -CHAMFER)
local r1, r2 = radii[1], radii[#SEATS]
local l1, l2 = above(r1[1], -CHAMFER), above(r2[1], -CHAMFER)
local n = #SEATS
for k = 1, 2 do
  local a, b = l1, l2
  if k == 2 then a, b = mirror(l1, down), mirror(l2, down) end
  local points = {at(O, a), at(c1, r1[k])}
  for i = 1, n - 1 do
    points[#points + 1] = at(shoulder[i], radii[i][k])
    points[#points + 1] = at(shoulder[i], radii[i + 1][k])
  end
  points[#points + 1] = at(c2, r2[k])
  points[#points + 1] = at(tail, b)
  path(nil, table.unpack(points))
  if k == 2 then
    line(at(O, l1), at(O, a))
    line(at(tail, l2), at(tail, b))
  end
end
line(at(c1, r1[2]), at(c1, r1[1]))
line(at(c2, r2[2]), at(c2, r2[1]))
for i = 1, n - 1 do
  local wide = radii[i][1].y > radii[i + 1][1].y and i or i + 1
  line(at(shoulder[i], radii[wide][2]), at(shoulder[i], radii[wide][1]))
end
-- The thread: its end, and its root in thin lines.
local stop = right(tail, -THREAD, tail.x - THREAD / 2, 24)
local root = above(r2[1], -1.35)
line(at(stop, r2[2]), at(stop, r2[1]))
line(at(stop, root), at(tail, root), THIN)
local under = mirror(root, down)
line(at(stop, under), at(tail, under), THIN)

layer("Centre lines")
line(right(O, -10), right(tail, 10), AXIS)

-- The bearings --------------------------------------------------------------

layer("Bearings")
local cuts = {}
local bo = above(O, BEARING.outer / 2)
local seat = radii[2][1]
local bi, bj = above(seat, BEARING.race), above(bo, -BEARING.race)
for _, s in ipairs{{shoulder[2], -1}, {shoulder[3], 1}} do
  local v = right(s[1], s[2] * BEARING.width)
  local a, b = s[2] < 0 and v or s[1], s[2] < 0 and s[1] or v
  local mid = right(a, BEARING.width / 2)
  for k = 1, 2 do
    local function lv(p) return k == 1 and p or mirror(p, down) end
    local o, j, i, r = lv(bo), lv(bj), lv(bi), lv(seat)
    local lo, hi = r, o
    cuts[#cuts + 1] = {box(RINGS, a, j, b, hi), 135, OTHER}
    cuts[#cuts + 1] = {box(RINGS, a, lo, b, i), 135, OTHER}
    for _, e in ipairs{a, b} do line(at(e, i), at(e, j), RINGS) end
    -- The ball, between the rings.
    local y = middle(o, r)
    local c = at(mid, y)
    radius(circle(c, BEARING.ball / 2, RINGS))
    line(at(right(mid, -7), y), at(right(mid, 7), y), AXIS)
  end
end

-- The gear ------------------------------------------------------------------

layer("Gear")
local core = middle(shoulder[2], shoulder[3])
local go, gr = up(GEAR.outer / 2), up(GEAR.root / 2)
local gm, gh = up(GEAR.rim / 2), up(GEAR.hub / 2)
local plane = line(at(core, O), at(core, go), AXIS)
local function pair(width) -- uprights as far on both sides
  local a = across(core.x - width / 2)
  return a, mirror(a, plane, core.x)
end
local g1, g2 = pair(GEAR.hubWidth)
local g3, g4 = pair(GEAR.width)
local g5, g6 = pair(GEAR.web)
local low = {}
for i, h in ipairs{go, gr, gm, gh} do
  low[i] = mirror(h, down)
  size("dy", {low[i], h}, 2 * h.y, -36 - 13 * (4 - i) - 14, 0)
end
size("dx", {g5, g6}, GEAR.web)
size("dx", {at(g3, go), at(g4, go)}, GEAR.width, core.x, 66)
size("dx", {at(g1, gh), at(g2, gh)}, GEAR.hubWidth, core.x, 76)
local floor = above(radii[3][1], -KEY.depth)
local roof = above(radii[3][1], KEY.over)
local pitch = middle(go, gr)
for k = 1, 2 do
  local function lv(i) return k == 1 and ({go, gr, gm, gh})[i] or low[i] end
  -- The key's way goes through the hub: its bore is higher above.
  local i, h, m, r = k == 1 and roof or radii[3][2], lv(4), lv(3), lv(2)
  local a = at(g1, i)
  cuts[#cuts + 1] = {path(TEETH, a, at(g1, h), at(g5, h), at(g5, m),
    at(g3, m), at(g3, r), at(g4, r), at(g4, m), at(g6, m), at(g6, h),
    at(g2, h), at(g2, i), a), 45, THIN}
  path(TEETH, at(g3, r), at(g3, lv(1)), at(g4, lv(1)), at(g4, r))
  local p = k == 1 and pitch or mirror(pitch, down)
  line(at(right(g3, -4), p), at(right(g4, 4), p), AXIS)
end

-- The keys ------------------------------------------------------------------

layer("Keys")
local k1 = right(shoulder[2], KEY.from)
local k2 = right(k1, KEY.length)
box(KEYS, k1, floor, k2, above(floor, 8))
local e1 = right(O, END_KEY.from)
local e2 = right(e1, END_KEY.length)
local sunk = above(radii[1][1], -END_KEY.depth)
box(HIDDEN, e1, sunk, e2, radii[1][1])

-- The section of a seat through its keyway, on the shaft's axis: its
-- lowest point is level with the seat's.
local function section(name, x, i, key)
  local c = at(right(tail, x), O)
  local d, half = SEATS[i][1], key.width / 2
  local y = math.sqrt(d * d / 4 - half * half)
  local a, b = node(c.x - half, y), node(c.x + half, y)
  local round = arc(c, a, b)
  local bottom = at(c, radii[i][2])
  rule("coincident", bottom, round)
  rule("horizontal", a, b)
  size("dx", {a, b}, key.width, c.x, d / 2 + 16)
  local f = above(radii[i][2], d - key.depth)
  local lines = path(nil, a, at(a, f), at(b, f), b)
  constrain("dy", {bottom, at(b, f)},
            {constraint = false, leader = {c.x + d / 2 + 12, 0}},
            "Dimensions")
  lines[#lines + 1] = round
  cuts[#cuts + 1] = {lines, 45, THIN}
  local t = above(radii[i][1], 6)
  line(at(c, mirror(t, down)), at(c, t), AXIS)
  line(at(right(c, -d / 2 - 6), O), at(right(c, d / 2 + 6), O), AXIS)
  text(name, c.x, -d / 2 - 16)
end
layer("Sections")
section("A-A", 50, 3, KEY)
section("B-B", 112, 1, END_KEY)

-- The wide seat from above, with its keyway.
layer("View from above")
local V = above(O, -128)
local v1, v2 = above(V, SEATS[3][1] / 2), above(V, -SEATS[3][1] / 2)
box(nil, shoulder[2], v2, shoulder[3], v1)
line(at(right(shoulder[2], -6), V), at(right(shoulder[3], 6), V), AXIS)
local w = above(V, KEY.width / 2)
local m1, m2 = right(k1, KEY.width / 2), right(k2, -KEY.width / 2)
local t1, t2 = at(m1, w), at(m2, w)
local u1, u2 = node(m1.x, 2 * V.y - w.y), node(m2.x, 2 * V.y - w.y)
rule("vertical", m1, u1)
rule("vertical", m2, u2)
arc(at(m1, V), t1, u1, KEYS) -- as wide below the axis as above it
arc(at(m2, V), u2, t2, KEYS)
line(t1, t2, KEYS)
line(u1, u2, KEYS)
constrain("dx", {at(k1, V), at(k2, V)},
          {constraint = false, leader = {core.x, -158}}, "Dimensions")

layer("Hatching")
for _, c in ipairs(cuts) do hatch(c[1], 3.5, c[2], c[3]) end

layer("Notes")
text("Shaft: C45, seats ground", 225, -96)
text("Gear: 16MnCr5, 34 teeth, module 3", 225, -106)
text("2 bearings 6206", 225, -116)
text("Keys: 12 x 8 x 36 and 8 x 7 x 18", 225, -126)
text("Keyway from above", core.x, -100)

dp.feature.hide{ids = aside, hidden = true}
