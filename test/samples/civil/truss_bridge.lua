-- Civil engineering: a Pratt truss bridge over a river, in meters: the
-- elevation, with its bearings, piers and piles; the plan of its floor
-- and wind bracing, below; its cross-section, on the right. The panels
-- share the span evenly: the span, the height and the width make it.
-- @impl 0f87-6b31-6c28-dd48
dp.document.setUnit{unit = "m"}
local SPAN, HEIGHT, PANELS = 48, 6.5, 8 -- an even number of panels
local WIDTH, ROAD = 7.6, 6.0 -- between trusses; between kerbs
local BEARING, PIER, FOOTING, PILE = 1.2, 5.0, 1.2, 7.0 -- heights
local PLAN, BESIDE = 25, 15 -- how far the other views are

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
local CHORD = {width = 3, color = "#204870"}
local WEB = {width = 2, color = "#204870"}
local LIGHT = {width = 1, color = "#5080a0"}
local AXIS = {line = "dash-dot", color = "#808080"}
local HIDDEN = {line = "dash", color = "#606060"}
local THIN = {width = 0.5, color = "#808080"}
local SOIL = {color = "#7a5a30", width = 1.5}
local WATER = {color = "#1f6fd0"}
local ROADWAY = {color = "#803010"}
local function on(name) dp.layer.setCurrent{layer = name} end
local function note(type, refs, x, y)
  constrain(type, refs, {constraint = false, leader = {x, y}}, "Dimensions")
end

-- The truss -----------------------------------------------------------------

layer("Dimensions")
dp.layer.rename{layer = "Default", name = "Truss"}
on("Truss")
local A = node(0, 0)
rule("coincident", A, {frame = "origin"})
local B = right(A, SPAN, SPAN / 2, -18.5)
local whole = line(A, B)
hide(whole.id)
local H = above(A, HEIGHT, -5, HEIGHT / 2)
local low, high = {[0] = A, [PANELS] = B}, {}
for i = 1, PANELS - 1 do
  low[i] = along(whole, i / PANELS)
  high[i] = at(low[i], H)
end
-- The members, and at each node the ones that meet there.
local meeting = {}
local function member(a, b, style)
  local l = line(a, b, style)
  for _, e in ipairs{{a, b, 0}, {b, a, 1}} do
    meeting[e[1]] = meeting[e[1]] or {}
    table.insert(meeting[e[1]], {l = l, end1 = e[3],
      way = math.atan(e[2].y - e[1].y, e[2].x - e[1].x)})
  end
  return l
end
local first, rake
for i = 1, PANELS do
  local l = member(low[i - 1], low[i], CHORD)
  first = first or l
  if i > 1 and i < PANELS then member(high[i - 1], high[i], CHORD) end
  if i < PANELS then member(low[i], high[i], WEB) end
end
rake = member(A, high[1], CHORD)
member(high[PANELS - 1], B, CHORD)
-- The diagonals go down toward the middle: they are in tension.
for i = 1, PANELS - 2 do
  if i < PANELS / 2 then
    member(high[i], low[i + 1], WEB)
  else
    member(low[i], high[i + 1], WEB)
  end
end
note("distance", {low[1], low[2]}, 1.5 * SPAN / PANELS, -3.2)
note("angle", {first, rake}, 3.4, 1.6)

-- The gussets: from member to member, around each node.
layer("Gussets")
for i = 0, 2 * PANELS - 1 do
  local n = i <= PANELS and low[i] or high[i - PANELS]
  local m = meeting[n]
  table.sort(m, function(p, q) return p.way < q.way end)
  local around = {}
  for k, e in ipairs(m) do
    around[k] = along(e.l, e.end1 == 0 and 0.12 or 0.88)
  end
  around[#around + 1] = #m > 2 and around[1] or n
  if #m == 2 then around[4] = around[1] end
  path(LIGHT, table.unpack(around))
end

-- The deck: its slab on the cross beams, and a railing.
layer("Deck")
local slab1, slab2, rail = above(A, 0.35), above(A, 0.6), above(A, 1.7)
local d1, d2 = right(A, -1.2), right(B, 1.2)
local slab = box(ROADWAY, d1, slab1, d2, slab2)
local hand = line(at(d1, rail), at(d2, rail), ROADWAY)
for i = 0, 2 * PANELS do
  local t = i / (2 * PANELS)
  line(along(slab[3], 1 - math.max(0.005, math.min(0.995, t))),
       along(hand, math.max(0.005, math.min(0.995, t))), THIN)
end

-- The bearings, the piers and the piles -------------------------------------

layer("Bearings")
local seat = above(A, -BEARING)
local a1, a2 = at(right(A, -0.8), seat), at(right(A, 0.8), seat)
path(WEB, A, a1, a2, A) -- pinned
local hub = at(B, above(A, -BEARING / 2))
local roller = circle(hub, BEARING / 2, WEB)
rule("coincident", B, roller)
line(at(right(B, -1), seat), at(right(B, 1), seat), WEB) -- rolling

layer("Piers")
local cap, sole = above(seat, -0.8), above(seat, -PIER, -9, -4)
local under = above(sole, -FOOTING, -9, -6.9)
local tip = above(under, -PILE, -9, -11)
local concrete, shafts = {}, {}
for i, n in ipairs{A, B} do
  concrete[#concrete + 1] = box(nil, right(n, -1.7), cap, right(n, 1.7), seat)
  local l, r = right(n, -1.1), right(n, 1.1)
  concrete[#concrete + 1] = box(nil, l, sole, r, cap)
  shafts[i] = {l, r}
  concrete[#concrete + 1] = box(nil, right(n, -2.6), under, right(n, 2.6),
                                sole)
end
layer("Piles")
for _, n in ipairs{A, B} do
  for _, x in ipairs{-1.8, 0, 1.8} do
    local c = x == 0 and n or right(n, x)
    box(HIDDEN, right(c, -0.4), tip, right(c, 0.4), under)
    line(at(c, above(tip, -0.6)), at(c, above(under, 0.4)), AXIS)
  end
end

-- The river -----------------------------------------------------------------

layer("River")
local flood, usual = above(A, -3.0), above(A, -4.4)
line(at(shafts[1][2], flood), at(shafts[2][1], flood),
     {color = WATER.color, line = "dash"})
line(at(shafts[1][2], usual), at(shafts[2][1], usual), WATER)
local bed = {{4, -4.9}, {11, -5.8}, {20, -6.6}, {29, -6.4}, {38, -5.6}}
local points = {at(shafts[1][2], above(A, -4.2))}
for i, b in ipairs(bed) do
  points[i + 1] = at(right(A, b[1]), above(A, b[2]))
end
points[#points + 1] = at(shafts[2][1], above(A, -4.2))
path(SOIL, table.unpack(points))
-- The banks, and the roads that come to the bridge.
for i, s in ipairs{-1, 1} do
  local n = i == 1 and A or B
  local e = i == 1 and d1 or d2
  path(SOIL, at(right(n, s * 10), slab2), at(e, slab2))
  path(SOIL, at(e, slab2), at(e, cap), at(shafts[i][i], cap))
end

-- The plan ------------------------------------------------------------------

layer("Plan")
local axis = above(A, -PLAN)
local p1, p2 = at(right(A, -4), axis), at(right(B, 4), axis)
local spine = line(p1, p2, AXIS)
local function pair(half)
  local hi = above(axis, half)
  return hi, mirror(hi, spine, nil, axis.y)
end
local t1 = up(axis.y + WIDTH / 2)
local t2 = mirror(t1, spine, nil, axis.y)
size("dy", {at(A, t2), at(A, t1)}, WIDTH, -6, axis.y)
for _, t in ipairs{t1, t2} do line(at(A, t), at(B, t), CHORD) end
local s1, s2 = pair(1.6)
for _, s in ipairs{s1, axis, s2} do
  line(at(A, s), at(B, s), LIGHT) -- the stringers
end
for i = 0, PANELS do
  line(at(low[i], t2), at(low[i], t1), WEB) -- the cross beams
  if i > 0 then -- the wind bracing
    line(at(low[i - 1], t1), at(low[i], t2), HIDDEN)
    line(at(low[i - 1], t2), at(low[i], t1), HIDDEN)
  end
end
local k1, k2 = pair(ROAD / 2)
local kerbs = {line(at(d1, k1), at(d2, k1), ROADWAY),
               line(at(d1, k2), at(d2, k2), ROADWAY)}
on("Piers")
for _, n in ipairs{A, B} do
  local w1, w2 = pair(WIDTH / 2 + 1.2)
  box(HIDDEN, right(n, -1.7), w2, right(n, 1.7), w1)
end

-- The cross-section, whose levels are those of the elevation ----------------

layer("Cross-section")
local C = right(B, BESIDE)
local plumb = line(at(C, sole), at(C, above(H, 1.5)), AXIS)
local function both(half)
  local a = right(C, -half)
  return a, mirror(a, plumb, C.x)
end
local c1 = across(C.x - WIDTH / 2)
local c2 = mirror(c1, plumb, C.x)
size("dx", {at(c1, H), at(c2, H)}, WIDTH, C.x, HEIGHT + 2.6)
for _, c in ipairs{c1, c2} do
  box(WEB, right(c, -0.2), A, right(c, 0.2), H)
end
local beam = above(H, -0.5)
box(WEB, c1, beam, c2, H)
box(WEB, c1, A, c2, slab1)
local knee = above(beam, -1.1)
local n1, n2 = both(WIDTH / 2 - 1.1)
line(at(c1, knee), at(n1, beam), WEB)
line(at(n2, beam), at(c2, knee), WEB)
on("Deck")
local r1, r2 = both(ROAD / 2)
local o1, o2 = both(WIDTH / 2 - 0.25)
local across1 = box(ROADWAY, o1, slab1, o2, slab2)
local kerb = above(slab2, 0.2)
local curbs = {box(ROADWAY, o1, slab2, r1, kerb),
               box(ROADWAY, r2, slab2, o2, kerb)}
on("Cross-section")
-- What may pass: 4.5 high over the road.
local free = up(slab2.y + 4.5)
box(HIDDEN, right(r1, 0.3), slab2, right(r2, -0.3), free)
size("dy", {at(C, slab2), at(C, free)}, 4.5, C.x + 1.5, 3)
on("Piers")
local q1, q2 = both(WIDTH / 2 + 1.2)
concrete[#concrete + 1] = box(nil, q1, cap, q2, seat)
for _, c in ipairs{c1, c2} do
  concrete[#concrete + 1] = box(nil, right(c, -0.9), sole, right(c, 0.9), cap)
end
concrete[#concrete + 1] = box(nil, right(q1, -0.6), under, right(q2, 0.6),
                              sole)
on("Bearings")
for _, c in ipairs{c1, c2} do
  box(WEB, right(c, -0.35), seat, right(c, 0.35), A)
end

layer("Hatching")
for _, c in ipairs(concrete) do hatch(c, 0.45, 45, THIN) end
for _, c in ipairs{slab, across1, curbs[1], curbs[2]} do
  hatch(c, 0.25, 135, {width = 0.5, color = ROADWAY.color})
end

layer("Notes")
text("Elevation", SPAN / 2, HEIGHT + 2)
text("Plan of the floor and its bracing", SPAN / 2, -PLAN + 6)
text("Cross-section", C.x, HEIGHT + 5)
text("Pinned", -3.4, -0.7)
text("Rolling", SPAN + 3.6, -0.7)
text("Flood level", SPAN / 2, -2.6)
text("Bored piles, 0.80", SPAN / 2, -12)
text("Steel S355; deck C35/45; piers C30/37", C.x, -PLAN + 2)
text("Camber: 60 mm at midspan", C.x, -PLAN)

dp.feature.hide{ids = aside, hidden = true}
