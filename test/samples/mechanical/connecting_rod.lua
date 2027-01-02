-- Mechanical: a connecting rod, in millimeters: its big end split and
-- bolted, with its shells, its small end with its bush, and a pocket in
-- the shank. The front view, and a section along it whose uprights are
-- projected from the front. A layer for each part.
-- @impl 0f87-6b31-6c28-dd48
local CENTERS = 180
local BIG, SMALL = 46, 22 -- radii of the eyes
local BIG_BORE, SMALL_BORE = 54, 24 -- diameters, in the rod
local PIN, GUDGEON = 50, 20 -- diameters, in the shells and the bush
local POCKET = {68, 14, 138, 8} -- each end: from the big eye, its radius
local THICK_BIG, THICK_SMALL, SHANK, WEB = 30, 26, 18, 6
local BOLT = {at = 35.5, width = 8, head = 13}
local SECTION = 105 -- from the front view down to the section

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
dp.layer.rename{layer = "Default", name = "Rod"}
dp.layer.setCurrent{layer = "Rod"}
local O = node(0, 0)
rule("coincident", O, {frame = "origin"})
local P = right(O, CENTERS, CENTERS / 2, -76)

-- Two arcs around a and b and their common tangents, as one outline.
local function link(a, ra, b, rb)
  local c = (ra - rb) / (b.x - a.x) -- the cosine to the tangent points
  local s = math.sqrt(1 - c * c)
  local at1, ab = node(a.x + ra * c, ra * s), node(a.x + ra * c, -ra * s)
  local bt, bb = node(b.x + rb * c, rb * s), node(b.x + rb * c, -rb * s)
  local left, right1 = arc(a, at1, ab), arc(b, bb, bt)
  for _, l in ipairs{line(at1, bt), line(ab, bb)} do
    rule("tangent", l, left)
    rule("tangent", l, right1)
  end
  return left, right1
end
local eye, little = link(O, BIG, P, SMALL)
radius(eye, -66, 48)
radius(little, CENTERS + 34, 34)
local big, small = circle(O, BIG_BORE / 2), circle(P, SMALL_BORE / 2)
diameter(big, -78, -34)
diameter(small, CENTERS + 40, -22)
local Q = right(O, POCKET[1], POCKET[1] / 2, -62)
local R = right(P, POCKET[3] - CENTERS, (POCKET[3] + CENTERS) / 2, -62)
local wide, narrow = link(Q, POCKET[2], R, POCKET[4])
radius(wide, POCKET[1] - 8, 56)
radius(narrow, POCKET[3] + 2, 48)

-- The cap: the big end is cut through its center.
local cut = {}
for _, s in ipairs{1, -1} do
  local p, q = pole(big, s), node(0, s * BIG)
  rule("coincident", q, eye)
  rule("vertical", O, q)
  cut[s] = line(p, q)
end

layer("Shells and bush")
local shells, bush = circle(O, PIN / 2, BRONZE), circle(P, GUDGEON / 2, BRONZE)
diameter(shells, -84, -8)
diameter(bush, CENTERS + 42, 4)

-- The bolts of the cap, inside it, and the oil hole of the small end.
layer("Bolts")
local bolts = {}
local head, seat, tip = right(O, -17), right(O, -10), right(O, 19)
for _, s in ipairs{1, -1} do
  local y = above(O, s * BOLT.at, s > 0 and -96 or nil, BOLT.at / 2)
  local half = {}
  for i, w in ipairs{BOLT.width / 2, BOLT.head / 2} do
    local hi = above(y, w)
    local lo = node(0, y.y - w)
    rule("symmetric", hi, lo, y)
    half[i] = {hi, lo}
  end
  box(HIDDEN, seat, half[1][2], tip, half[1][1])
  box(HIDDEN, head, half[2][2], seat, half[2][1])
  bolts[s] = y
end
layer("Oil ways")
for _, s in ipairs{1, -1} do
  local v = right(P, s * 2)
  local a = node(v.x, math.sqrt(GUDGEON ^ 2 / 4 - 4))
  local b = node(v.x, math.sqrt(SMALL ^ 2 - 4))
  rule("vertical", v, a)
  rule("vertical", v, b)
  rule("coincident", a, bush)
  rule("coincident", b, little)
  line(a, b, HIDDEN)
end

layer("Centre lines")
local w1, e1 = right(O, -BIG - 8), right(P, SMALL + 8)
line(w1, e1, AXIS)
for _, on in ipairs{{O, BIG + 8}, {P, SMALL + 8}} do
  local t = above(O, on[2])
  line(at(on[1], mirror(t, {frame = "x-axis"})), at(on[1], t), AXIS)
end
for _, s in ipairs{1, -1} do
  line(at(right(head, -5), bolts[s]), at(right(tip, 5), bolts[s]), AXIS)
end

-- The section along the axis ------------------------------------------------

local Z = above(O, -SECTION, CENTERS + 62, -SECTION / 2)
local spine = line(at(w1, Z), at(e1, Z), AXIS)
local function levels(t, x)
  local hi = above(Z, t / 2)
  local lo = mirror(hi, spine, nil, Z.y)
  if x then size("dy", {at(x, lo), at(x, hi)}, t, x.x, Z.y) end
  return {hi, lo}
end
-- The thicknesses, each measured once, over the half above the axis.
local zb, zs, zk, zw = levels(THICK_BIG), levels(THICK_SMALL), levels(SHANK),
                       levels(WEB)
local b1, b2, b3 = side(eye, -1), side(big, -1), side(big, 1)
local b4 = right(O, BIG)
local p1, p2 = side(wide, -1), side(narrow, 1)
local s2, s3, s4 = side(small, -1), side(small, 1), side(little, 1)
local neck, foot = right(p1, -3), right(p2, 6)
local s1 = right(s2, -8)

dp.layer.setCurrent{layer = "Rod"}
local cuts = {}
cuts[1] = box(nil, b1, zb[2], b2, zb[1])
cuts[2] = box(nil, s3, zs[2], s4, zs[1])
-- From bore to bore: thick at both ends, a web between the pocket's ends.
local function outline(i)
  return at(b3, zb[i]), at(b4, zb[i]), at(neck, zk[i]), at(p1, zk[i]),
         at(p1, zw[i]), at(p2, zw[i]), at(p2, zk[i]), at(foot, zk[i]),
         at(s1, zs[i]), at(s2, zs[i])
end
local over, below = path(nil, outline(1)), path(nil, outline(2))
local long = {line(at(b3, zb[2]), at(b3, zb[1])),
              line(at(s2, zs[2]), at(s2, zs[1]))}
for _, l in ipairs(over) do long[#long + 1] = l end
for _, l in ipairs(below) do long[#long + 1] = l end
cuts[3] = long
for i = 1, 2 do -- the bores, behind the cut
  line(at(b2, zb[i]), at(b3, zb[i]))
  line(at(s2, zs[i]), at(s3, zs[i]))
end
dp.layer.setCurrent{layer = "Shells and bush"}
local soft = {}
for _, e in ipairs{{b2, shells, -1}, {b3, shells, 1}} do
  local v = side(e[2], e[3])
  local t = levels(THICK_BIG - 4)
  soft[#soft + 1] = box(BRONZE, v.x < e[1].x and v or e[1], t[2],
                        v.x < e[1].x and e[1] or v, t[1])
end
for _, e in ipairs{{s2, -1}, {s3, 1}} do
  local v = side(bush, e[2])
  soft[#soft + 1] = box(BRONZE, v.x < e[1].x and v or e[1], zs[2],
                        v.x < e[1].x and e[1] or v, zs[1])
end
dp.layer.setCurrent{layer = "Centre lines"}
for _, v in ipairs{O, P} do
  local t = above(Z, THICK_BIG / 2 + 8)
  line(at(v, mirror(t, spine, nil, Z.y)), at(v, t), AXIS)
end

layer("Hatching")
for i, c in ipairs(cuts) do hatch(c, 5, i == 1 and 135 or 45, THIN) end
for _, c in ipairs(soft) do hatch(c, 1.6, 135, BRONZE) end

-- What the section measures.
local function shown(v, z, x)
  constrain("dy", {at(v, z[2]), at(v, z[1])},
            {constraint = false, leader = {x, Z.y}}, "Dimensions")
end
shown(b1, zb, -66)
shown(s4, zs, CENTERS + 40)
shown(neck, zk, 38)
shown(p2, zw, 128)

layer("Notes")
text("Rod: 42CrMo4, forged", 90, -148)
text("Cap and rod machined together: do not mix", 90, -156)
text("Shells: bronze on steel; bush: CuSn8", 90, -164)
text("2 bolts M8 x 36, class 12.9, 35 Nm", 90, -172)
text("Section along the axis", 90, -132)

dp.feature.hide{ids = aside, hidden = true}
