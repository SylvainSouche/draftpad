-- Civil engineering: a side road joining a main road at an angle, in
-- meters. The kerbs come from the center lines, the widths, the angle and
-- two radii; the markings, the drains, the water main, the lights and the
-- trees follow them. A cross-section of the main road is below.
-- @impl 0f87-6b31-6c28-dd48
dp.document.setUnit{unit = "m"}
local MAIN, SIDE = 7.0, 5.5 -- the widths
local ANGLE = 70 -- degrees, from the main road to the side road
local RIGHT, LEFT, FOOTWAY = 8, 12, 2 -- the kerb radii; the footway
local REACH, LENGTH = 35, 40 -- each way on the main road; up the side one
local SECTION = 27 -- from the main road down to its cross-section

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
-- A point on a line, at a part of its length.
local function along(l, t)
  local p = node(l.a.x + (l.b.x - l.a.x) * t, l.a.y + (l.b.y - l.a.y) * t)
  hide(constrain("curveParameter", {p, l}, {value = t}))
  return p
end
-- A point drawn as a symbol of the library, with a tag: L3 is the third
-- light.
local count = {}
local function symbol(p, key, tag, scale, color)
  count[tag] = (count[tag] or 0) + 1
  dp.feature.set{id = p.id, name = tag .. count[tag], solve = false}
  dp.feature.style{ids = {p.id}, style = {
    point = "dot", size = 3, color = color,
    annotation = {symbol = "draftpad/" .. key, unit = "drawing",
                  size = scale, leader = false, offset = {0, 0}}}}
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
local KERB = {width = 2}
local BACK = {width = 1, color = "#606060"}
local PAINT = {width = 2, color = "#b08000"}
local DASHES = {width = 2, color = "#b08000", line = "dash"}
local THIN = {width = 0.5, color = "#909090"}
local SEWER = {width = 2, color = "#7a5230", line = "dash"}
local WATER = {width = 1.5, color = "#1f6fd0", line = "dash-dot"}
local CABLE = {width = 1, color = "#b03090", line = "dot"}
local function on(name) dp.layer.setCurrent{layer = name} end

-- The center lines, crossing at the origin ----------------------------------

layer("Dimensions")
dp.layer.rename{layer = "Default", name = "Center lines"}
on("Center lines")
local t = math.rad(ANGLE)
local ux, uy = math.cos(t), math.sin(t) -- along the side road
local O = node(0, 0)
rule("coincident", O, {frame = "origin"})
local W, E = right(O, -REACH, -REACH / 2, -14), right(O, REACH, REACH / 2, -14)
local N = node(LENGTH * ux, LENGTH * uy)
local main, side = line(W, E, AXIS), line(O, N, AXIS)
constrain("angle", {main, side}, {value = ANGLE, leader = {6, 4}},
          "Dimensions")
size("length", {side}, LENGTH, LENGTH * ux - 14, LENGTH * uy / 2 + 8)

-- The kerbs and the footways ------------------------------------------------

layer("Kerbs and footways")
local below, walk = up(-MAIN / 2), up(-MAIN / 2 - FOOTWAY)
size("dy", {at(W, below), W}, MAIN / 2, -REACH - 4, -MAIN / 4)
size("dy", {at(W, walk), at(W, below)}, FOOTWAY, -REACH - 4,
     -MAIN / 2 - 1)
local opposite = line(at(W, below), at(E, below), KERB)
line(at(W, walk), at(E, walk), BACK)

-- One side of the junction: s is 1 on the right of the side road, -1 on
-- its left. An edge of the main road, an arc, an edge of the side road,
-- at given distances from the center lines.
local function corner(s, h, w, r, style)
  -- The center of the arc is r inside both edges.
  local cy = h + r
  local cx = (cy * ux + s * (w + r)) / uy
  local nx, ny = -s * uy, s * ux -- from the center to the side road
  local c = node(cx, cy)
  local a, b = node(cx, h), node(cx + r * nx, cy + r * ny)
  local e = node(s * REACH, h)
  local far = node(LENGTH * ux + s * w * uy, LENGTH * uy - s * w * ux)
  local edge, rise = line(e, a, style), line(b, far, style)
  local bend = arc(c, s > 0 and b or a, s > 0 and a or b, style)
  rule("horizontal", edge)
  rule("vertical", e, s > 0 and E or W)
  rule("parallel", side, rise)
  rule("tangent", edge, bend)
  rule("tangent", rise, bend)
  local stop = line(N, far)
  hide(stop.id)
  rule("orthogonal", side, stop)
  return {edge = edge, rise = rise, bend = bend, far = far, e = e}
end
local kerb, back = {}, {}
for _, s in ipairs{1, -1} do
  local r = s > 0 and RIGHT or LEFT
  local k = corner(s, MAIN / 2, SIDE / 2, r, KERB)
  local x = s * REACH + s * 4
  size("dy", {s > 0 and E or W, k.e}, MAIN / 2, x, MAIN / 4)
  size("distance", {N, k.far}, SIDE / 2, LENGTH * ux + s * 4,
       LENGTH * uy + 3)
  -- The radius is written halfway to the middle of the arc.
  local mx, my = -s * uy, s * ux - 1
  local half = r / 2 / math.sqrt(mx * mx + my * my)
  radius(k.bend, k.bend.c.x + mx * half, k.bend.c.y + my * half)
  -- The footway follows the kerb: the same center, a smaller radius.
  local f = corner(s, MAIN / 2 + FOOTWAY, SIDE / 2 + FOOTWAY, r - FOOTWAY,
                   BACK)
  rule("coincident", f.bend.c, k.bend.c)
  size("dy", {k.e, f.e}, FOOTWAY, x, MAIN / 2 + 1)
  kerb[s], back[s] = k, f
end

-- The markings --------------------------------------------------------------

layer("Markings")
-- A line square across the side road, at a part of its length, from edge
-- to edge: left, middle, right.
local function crossing(t)
  local m = along(side, t)
  local ends = {}
  for _, s in ipairs{-1, 1} do
    local w = s * SIDE / 2
    local p = node(m.x + w * uy, m.y - w * ux)
    local l = line(m, p)
    hide(l.id)
    rule("orthogonal", side, l)
    rule("coincident", p, kerb[s].rise)
    ends[s] = p
  end
  return ends[-1], m, ends[1]
end
-- A zebra between two such lines: its bars go the way of the traffic.
local function zebra(l1, l2, bars)
  hide(l1.id)
  hide(l2.id)
  for i = 0, bars - 1 do
    local u, v = (i + 0.25) / bars, (i + 0.75) / bars
    local a, b, c, d = along(l1, u), along(l1, v), along(l2, v), along(l2, u)
    hatch(path(PAINT, a, b, c, d, a), 0.35, 30, {width = 1,
                                                 color = PAINT.color})
  end
end
local a1, m1, b1 = crossing(0.44)
local a2, _, b2 = crossing(0.52)
zebra(line(a1, b1), line(a2, b2), 6)
-- Give way: who comes down the side road stops before the main one.
local a3, m3 = crossing(0.36)
line(a3, m3, {width = 4, color = PAINT.color})
line(m3, m1, PAINT)
line(along(side, 0.55), N, DASHES)
-- Across the main road, on the left.
local z1, z2 = right(O, -22), right(O, -19)
local near = kerb[-1].e
zebra(line(at(z1, below), at(z1, near)), line(at(z2, below), at(z2, near)), 7)
line(W, right(z1, -1), DASHES)
line(right(z2, 1), right(O, -9), DASHES)
line(right(O, -9), right(O, 10), {width = 1, color = PAINT.color,
                                  line = "dot"})
-- A refuge in the middle of the main road, and the lines around it.
on("Kerbs and footways")
local i1, i2 = right(O, 19), right(O, 25)
local h1 = above(O, 0.6)
local h2 = mirror(h1, {frame = "x-axis"})
local island = box(KERB, i1, h2, i2, h1)
hatch(island, 0.4, 45, THIN)
on("Markings")
local v1, v2 = right(i1, -5), right(i2, 5)
for _, h in ipairs{h1, h2} do
  line(v1, at(i1, h), PAINT)
  line(at(i2, h), v2, PAINT)
end
line(right(O, 10), v1, DASHES)
-- The arrows of the lanes.
for _, a in ipairs{{-28, -MAIN / 4, 1}, {30.5, MAIN / 4, -1},
                   {-13, -MAIN / 4, 1}} do
  local h, tip = above(O, a[2]), right(O, a[1] + a[3] * 1.5)
  local neck = right(tip, -a[3])
  line(at(right(tip, -a[3] * 3), h), at(tip, h), PAINT)
  for _, d in ipairs{-0.35, 0.35} do
    line(at(neck, above(h, d)), at(tip, h), PAINT)
  end
end

-- The drains ----------------------------------------------------------------

layer("Drains")
local depth = above(O, -1.4)
local sewer = line(at(W, depth), at(E, depth), SEWER)
local function manhole(p)
  return symbol(p, "plumbing/inspection-chamber", "M", 2.2, SEWER.color)
end
manhole(along(sewer, 0.12))
manhole(along(sewer, 0.9))
local junction = manhole(along(sewer, 0.5))
local head = manhole(along(side, 0.8))
line(head, junction, SEWER)
-- The gullies are at the kerbs, each with its pipe to the sewer.
local function gully(l, t)
  local g = symbol(along(l, t), "plumbing/gully", "G", 1.3, SEWER.color)
  local p = node(g.x, sewer.a.y)
  rule("vertical", g, p)
  rule("coincident", p, sewer)
  line(g, p, SEWER)
end
gully(opposite, 0.2)
gully(opposite, 0.65)
gully(opposite, 0.95)
gully(kerb[-1].edge, 0.4)
gully(kerb[1].edge, 0.25)
for _, s in ipairs{-1, 1} do
  local g = symbol(along(kerb[s].rise, 0.55), "plumbing/gully", "G", 1.3,
                   SEWER.color)
  local d = g.x * ux + g.y * uy
  local p = node(d * ux, d * uy)
  rule("coincident", p, side)
  rule("orthogonal", side, line(g, p, SEWER))
end

-- The houses, and the water that comes to them ------------------------------

layer("Houses")
local ground = above(O, 13.5)
local houses = {
  box(KERB, right(O, 17), ground, right(O, 28), above(ground, 8)),
  box(KERB, right(O, -31), above(ground, 1), right(O, -21),
      above(ground, 9))}
for _, h in ipairs(houses) do hatch(h, 1, 45, THIN) end

layer("Water")
local trench = above(walk, 0.7)
local pipe = line(at(W, trench), at(E, trench), WATER)
for _, t in ipairs{0.1, 0.5, 0.95} do
  symbol(along(pipe, t), "plumbing/gate-valve", "V", 1.6, WATER.color)
end
symbol(along(pipe, 0.3), "plumbing/tap", "H", 1.8, "#d02828") -- a hydrant
for i, h in ipairs(houses) do
  local enters = along(h[1], i == 1 and 0.9 or 0.5)
  local tee = node(enters.x, pipe.a.y)
  rule("vertical", enters, tee)
  rule("coincident", tee, pipe)
  line(tee, enters, WATER)
end

layer("Lighting")
local function lamps(l, ...)
  local last
  for _, t in ipairs{...} do
    local p = symbol(along(l, t), "electrical/light-point", "L", 1.8,
                     CABLE.color)
    if last then line(last, p, CABLE) end
    last = p
  end
end
lamps(back[-1].edge, 0.12, 0.85)
lamps(back[1].edge, 0.15, 0.8)
lamps(back[-1].rise, 0.2, 0.85)
lamps(line(at(W, walk), at(E, walk), CABLE), 0.03, 0.35, 0.66, 0.97)

layer("Trees")
local verge = above(walk, -2.4)
local row = line(at(W, verge), at(E, verge))
hide(row.id)
for i = 0, 6 do
  symbol(along(row, (i + 0.5) / 7), "general/tree", "T", 3.6, "#308030")
end

-- The cross-section of the main road ----------------------------------------

layer("Cross-section")
local D = above(O, -SECTION)
local function pair(half)
  local a = right(O, -half)
  return a, mirror(a, {frame = "y-axis"}, 0)
end
local e1 = across(-MAIN / 2)
local e2 = mirror(e1, {frame = "y-axis"}, 0)
size("dx", {at(e1, D), at(e2, D)}, MAIN, 0, D.y + 2.2)
local k1, k2 = pair(MAIN / 2 + 0.3)
local f1, f2 = pair(MAIN / 2 + FOOTWAY)
-- The courses, from the surface down, each fallen toward the kerbs.
local last
for i, d in ipairs{0, 0.15, 0.4, 0.8} do
  local edge = i == 1 and D or above(D, -d)
  local crown = above(edge, 0.12)
  local l, m, r = at(e1, edge), at(O, crown), at(e2, edge)
  local top = path(i == 1 and KERB or BACK, l, m, r)
  if last then
    local course = {last[1], last[2], top[1], top[2],
                    line(last[1].a, l, BACK), line(last[2].b, r, BACK)}
    hatch(course, 0.12 + 0.08 * i, i % 2 == 0 and 45 or 135, THIN)
  end
  last = top
end
local foot, slab = above(D, 0.15), above(D, 0.03)
local stone = above(D, -0.35)
for _, k in ipairs{{k1, e1, f1, k1}, {e2, k2, k2, f2}} do
  hatch(box(KERB, k[1], stone, k[2], foot), 0.12, 45, THIN)
  hatch(box(BACK, k[3], slab, k[4], foot), 0.1, 135, THIN)
end
local g1, g2 = pair(MAIN / 2 + FOOTWAY + 3)
line(at(g1, slab), at(f1, slab), {color = "#7a5a30"})
line(at(f2, slab), at(g2, slab), {color = "#7a5a30"})
on("Drains")
local s1 = right(O, 1.4)
radius(circle(at(s1, above(D, -2.6)), 0.25, SEWER))
box(HIDDEN, right(s1, -0.6), above(D, -3), right(s1, 0.6), last[1].a)
on("Water")
radius(circle(at(right(f2, -0.7), above(D, -1.3)), 0.12, WATER))
on("Lighting")
local mast1, mast2 = right(f2, 0.1), right(f2, 0.25)
local head1, head2 = above(D, 6.8), above(D, 7)
box(CABLE, mast1, slab, mast2, head2)
box(CABLE, right(mast1, -1.8), head1, mast1, head2)

layer("Notes")
text("Main road", -29.5, 1.6)
text("Side road", 0.7 * LENGTH * ux - 1.2, 0.7 * LENGTH * uy)
text("Give way", 0.36 * LENGTH * ux - 6.5, 0.36 * LENGTH * uy)
text("Cross-section of the main road, from the west", 0, -SECTION - 4.2)
text("Surface 0.15, base 0.25, sub-base 0.40; fall 3.5 % to the kerbs",
     0, -SECTION - 5.8)
text("Refuge", 22, 2)

dp.feature.hide{ids = aside, hidden = true}
