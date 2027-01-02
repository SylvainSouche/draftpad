-- Building: a three-bedroom flat, in millimeters. The rooms are given by
-- their clear sizes, from face to face, so a thicker wall moves its
-- neighbors, not the rooms. The fixtures stand on their walls, and the
-- cables, pipes and ducts go from one shaft to them, a layer each.
-- @impl 0f87-6b31-6c28-dd48
local OUTER, INNER = 200, 100 -- the walls
local LIVING, BED1, BED2 = 5000, 3400, 3400 -- clear widths, in front
local TOILET, BATH = 1200, 2300 -- clear widths, at the back
local FRONT, HALL, BACK = 3700, 1300, 3000 -- clear depths
local BALCONY = 1500

-- The axes, as the clear sizes put them.
local MID = (OUTER + INNER) / 2
local X1 = LIVING + MID
local X2 = X1 + BED1 + INNER
local X3 = X2 + BED2 + MID
local XA = X1 + TOILET + INNER
local XB = XA + BATH + INNER
local Y1 = FRONT + MID
local Y2 = Y1 + HALL + INNER
local Y3 = Y2 + BACK + MID

-- Making features -----------------------------------------------------------

local aside = {} -- what is hidden at the end: helpers, and their rules

-- All is made where it goes: it is solved once, at the end.
local function make(t)
  t.solve = false
  return dp.feature.create(t).id
end
local function hide(id)
  aside[#aside + 1] = id
  return id
end
-- A point is kept with its place, to work out from it where others are.
local DOT = {point = "dot", size = 1, color = "#505050"}
local function point(x, y)
  local id = make{type = "point", anonymous = true, params = {x, y},
                  style = DOT}
  return {id = id, x = x, y = y}
end
local function line(a, b, style, attributes)
  local id = make{type = "line", refs = {a.id, b.id}, style = style,
                  attributes = attributes}
  return {id = id, a = a, b = b}
end
-- A rule or a size of a detail does not show: see the hidden features.
local function rule(type, ...)
  return hide(make{type = type, refs = {...}})
end
local function size(type, refs, value)
  return hide(make{type = type, refs = refs, props = {value = value}})
end
local function text(s, x, y)
  make{type = "text", props = {text = s, position = {x, y}}}
end
local function level(a, b) return math.abs(a.y - b.y) < 1 end
local function upright(a, b) return math.abs(a.x - b.x) < 1 end
-- Keeps b level with a, or upright over it.
local function align(way, a, b)
  rule(way == "h" and "horizontal" or "vertical", a.id, b.id)
end
-- A point on a line, at a part of its length.
local function along(l, t)
  local p = point(l.a.x + (l.b.x - l.a.x) * t, l.a.y + (l.b.y - l.a.y) * t)
  hide(make{type = "curveParameter", refs = {p.id, l.id},
            props = {value = t}})
  return p
end

-- The walls -----------------------------------------------------------------

local floor -- the one being made: its name, its axes, its faces

local function layer(name)
  dp.layer.create{name = floor.name .. ": " .. name}
end

local function walls(width, ...)
  local ids = {}
  for i, l in ipairs{...} do
    ids[i] = l.id
    table.insert(floor.axes, l)
  end
  dp.geometry.wall{ids = ids, width = width}
end

-- An opening whose near side is held at a distance from a point of its
-- wall's axis, after it, or before it when the distance is negative.
local function opening(kind, l, from, away, width, swing, hinge)
  local flat = level(l.a, l.b)
  local mid = away + (away < 0 and -width or width) / 2
  local x = from.x + (flat and mid or 0)
  local y = from.y + (flat and 0 or mid)
  local made = dp.geometry.opening{wall = l.id, kind = kind, width = width,
                                   at = {x, y}, swing = swing, hinge = hinge}
  -- Every axis here goes to the right or up.
  local side = away > 0 and "start" or "end"
  for _, f in ipairs(dp.feature.list{type = "jamb"}) do
    if f.refs[1] == made.id and f.props.side == side then
      size("distance", {from.id, f.id}, math.abs(away))
    end
  end
end

-- The faces of the walls of the floor, to put things on.
local function seeFaces()
  local of
  for _, l in ipairs(dp.tab.list().tabs[1].layers) do
    if l.name == floor.name .. ": walls" then of = l.id end
  end
  floor.faces = {}
  for _, f in ipairs(dp.feature.list{type = "face"}) do
    if f.layer == of then
      local s, e = f.vertices.start, f.vertices["end"]
      table.insert(floor.faces, {id = f.id, a = {x = s[1], y = s[2]},
                                 b = {x = e[1], y = e[2]}})
    end
  end
end

-- How far a face is from a place, across it, and where along it is the
-- nearest; nothing when that is past its ends.
local function across(f, x, y)
  local flat = level(f.a, f.b)
  local from, to = f.a[flat and "x" or "y"], f.b[flat and "x" or "y"]
  local t = ((flat and x or y) - from) / (to - from)
  if t < 0.001 or t > 0.999 then return nil end
  return (flat and y or x) - f.a[flat and "y" or "x"], t, flat
end

-- The point of the nearest wall's face, the way from it into the room, and
-- the face. A window takes the place of a stretch of it: the point is on
-- the line of the others all the same.
local function onWall(x, y)
  local axis, off, t, flat
  for _, f in ipairs(floor.axes) do
    local d, u, h = across(f, x, y)
    if d and (not off or math.abs(d) < math.abs(off)) then
      axis, off, t, flat = f, d, u, h
    end
  end
  local s = off < 0 and -1 or 1
  local over, way = flat and "y" or "x", flat and "x" or "y"
  local face, near
  for _, f in ipairs(floor.faces) do
    local d = (f.a[over] - axis.a[over]) * s
    if level(f.a, f.b) == flat and d > 0 and d <= OUTER / 2 + 1 then
      local mid = (f.a[way] + f.b[way]) / 2
      local gap = math.abs(mid - (flat and x or y))
      if not near or gap < near then face, near = f, gap end
    end
  end
  local foot = along(axis, t)
  local p = flat and point(foot.x, face.a.y) or point(face.a.x, foot.y)
  align(flat and "v" or "h", foot, p)
  rule("coincident", p.id, face.id)
  return p, flat and {x = 0, y = s} or {x = s, y = 0}, face
end

-- A point of a room, at a part of the way from an axis to the one across:
-- the axes go on where a face stops at a window or a door.
local function place(x, y)
  local before, after
  for _, f in ipairs(floor.axes) do
    local d, t, flat = across(f, x, y)
    if d and not flat then
      local side = {f = f, d = math.abs(d), t = t}
      if d > 0 and (not before or side.d < before.d) then before = side end
      if d < 0 and (not after or side.d < after.d) then after = side end
    end
  end
  local span = line(along(before.f, before.t), along(after.f, after.t))
  hide(span.id)
  return along(span, before.d / (before.d + after.d))
end

-- Fixtures ------------------------------------------------------------------

local THIN = {width = 1, color = "#505050"}

-- The four sides of a box, from its corners a, b, c and d in turn: a to b
-- is its back.
local function sides(a, b, c, d, style)
  return {a = a, b = b, c = c, d = d, back = line(a, b, style),
          right = line(b, c, style), front = line(c, d, style),
          left = line(d, a, style)}
end
local function sized(box, width, depth)
  size("distance", {box.a.id, box.b.id}, width)
  size("distance", {box.b.id, box.c.id}, depth)
  return box
end

-- A box with its back on the wall nearest to a place, its middle there.
local function box(x, y, width, depth)
  local p, n, face = onWall(x, y)
  local flat = n.x == 0
  local ux, uy = flat and 1 or 0, flat and 0 or 1
  local function corner(s, d)
    return point(p.x + ux * s * width / 2 + n.x * d,
                 p.y + uy * s * width / 2 + n.y * d)
  end
  local a, b, c, d = corner(-1, 0), corner(1, 0), corner(1, depth),
                     corner(-1, depth)
  rule("coincident", a.id, face.id)
  rule("symmetric", a.id, b.id, p.id)
  align(flat and "v" or "h", b, c)
  align(flat and "v" or "h", a, d)
  align(flat and "h" or "v", c, d)
  return sized(sides(a, b, c, d, THIN), width, depth)
end

-- A box around a place of a room.
local function island(x, y, width, depth, style)
  local p = place(x, y)
  local w, h = width / 2, depth / 2
  local a, b = point(p.x - w, p.y - h), point(p.x + w, p.y - h)
  local c, d = point(p.x + w, p.y + h), point(p.x - w, p.y + h)
  align("h", a, b)
  align("v", b, c)
  align("h", c, d)
  align("v", d, a)
  rule("symmetric", a.id, c.id, p.id)
  return sized(sides(a, b, c, d, style or THIN), width, depth)
end

-- A point of a box: u of its width from a to b, v of its depth from its
-- back.
local function at(b, u, v)
  local s, t = along(b.back, u), along({id = b.right.id, a = b.b, b = b.c}, v)
  local flat = level(b.a, b.b)
  local p = flat and point(s.x, t.y) or point(t.x, s.y)
  align(flat and "v" or "h", s, p)
  align(flat and "h" or "v", t, p)
  return p
end
-- A box in a box, between two of its points.
local function inner(b, u1, v1, u2, v2)
  local flat = level(b.a, b.b)
  local p, r = at(b, u1, v1), at(b, u2, v2)
  local q = flat and point(r.x, p.y) or point(p.x, r.y)
  local s = flat and point(p.x, r.y) or point(r.x, p.y)
  align(flat and "h" or "v", p, q)
  align(flat and "v" or "h", q, r)
  align(flat and "h" or "v", r, s)
  align(flat and "v" or "h", s, p)
  return sides(p, q, r, s, THIN)
end
-- A line across a box, at a part of its depth.
local function rung(b, v)
  local p = along({id = b.right.id, a = b.b, b = b.c}, v)
  local q = along({id = b.left.id, a = b.d, b = b.a}, 1 - v)
  return line(p, q, THIN)
end
local function round(p, radius, style)
  local c = make{type = "circle", refs = {p.id}, params = {radius},
                 style = style or THIN}
  size("length", {c}, radius)
  return c
end

local function wc(x, y)
  local b = box(x, y, 380, 680)
  rung(b, 0.28)
  b.waste = at(b, 0.5, 0.66)
  local bowl = make{type = "circle", refs = {b.waste.id}, params = {190},
                    style = THIN}
  rule("tangent", b.right.id, bowl)
  b.cold = at(b, 0.3, 0.1)
  return b
end
local function basin(x, y, width, depth)
  local b = box(x, y, width or 600, depth or 480)
  b.waste = at(b, 0.5, 0.55)
  round(b.waste, 0.36 * (depth or 480))
  b.cold, b.hot = at(b, 0.35, 0.08), at(b, 0.65, 0.08)
  return b
end
local function bath(x, y)
  local b = box(x, y, 1700, 750)
  inner(b, 0.04, 0.09, 0.96, 0.91)
  b.waste = at(b, 0.14, 0.5)
  round(b.waste, 40)
  b.cold, b.hot = at(b, 0.1, 0.04), at(b, 0.2, 0.04)
  return b
end
local function bed(x, y, width)
  local b = box(x, y, width, 2000)
  if width > 1000 then
    inner(b, 0.06, 0.04, 0.47, 0.22)
    inner(b, 0.53, 0.04, 0.94, 0.22)
  else
    inner(b, 0.15, 0.04, 0.85, 0.22)
  end
  rung(b, 0.3)
  return b
end
local function wardrobe(x, y, width, depth)
  local b = box(x, y, width, depth or 600)
  inner(b, 0.02, 0.46, 0.98, 0.54) -- the rail
  return b
end
local function sofa(b)
  inner(b, 0, 0, 1, 0.28)
  inner(b, 0, 0.28, 0.1, 1)
  inner(b, 0.9, 0.28, 1, 1)
  return b
end
local function desk(x, y, width)
  local b = box(x, y, width, 700)
  round(at(b, 0.5, 1), 240) -- the chair
  return b
end
-- A table for six, the chairs a part of a box that does not show.
local function dining(x, y)
  local b = island(x, y, 2000, 1900)
  for _, l in ipairs{b.back, b.right, b.front, b.left} do hide(l.id) end
  inner(b, 0, 0.26, 1, 0.74)
  for _, u in ipairs{0.06, 0.38, 0.7} do
    inner(b, u, 0, u + 0.24, 0.22)
    inner(b, u, 0.78, u + 0.24, 1)
  end
end
local function washer(x, y)
  local b = box(x, y, 600, 600)
  round(at(b, 0.5, 0.55), 200)
  b.waste, b.cold = at(b, 0.8, 0.1), at(b, 0.3, 0.1)
  return b
end


-- Networks ------------------------------------------------------------------

local COLD = {color = "#1f6fd0", width = 2}
local HOT = {color = "#d02828", width = 2}
local WASTE = {color = "#7a5230", width = 3}
local LIGHTS = {color = "#c09000", width = 1, line = "dash"}
local POWER = {color = "#0a8a50", width = 1}

local bore = 0 -- the diameter of the pipes made next, or
local cable    -- the section of the cables

local function run(a, b, style)
  local what = cable and {name = "cable", type = "text", value = cable} or
               {name = "diameter", type = "length", value = bore}
  return line(a, b, style, {what})
end
-- From a to b, squarely: level first ("h") or upright first ("v").
-- Returns its first stretch.
local function route(a, way, b, style)
  if level(a, b) or upright(a, b) then return run(a, b, style) end
  local c = way == "h" and point(b.x, a.y) or point(a.x, b.y)
  align(way, a, c)
  align(way == "h" and "v" or "h", c, b)
  local first = run(a, c, style)
  run(c, b, style)
  return first
end
-- From a point, squarely, to the nearest place of a stretch.
local function tee(stretch, p, style)
  local flat = level(stretch.a, stretch.b)
  local t = flat and point(p.x, stretch.a.y) or point(stretch.a.x, p.y)
  align(flat and "v" or "h", p, t)
  rule("coincident", t.id, stretch.id)
  run(t, p, style)
end
-- From a riser to many points: a pipe to the farthest on each side, and
-- the others from it.
local function serve(riser, style, points)
  local sidesOf = {{}, {}}
  for _, p in ipairs(points) do
    table.insert(sidesOf[p.x < riser.x and 1 or 2], p)
  end
  for _, some in ipairs(sidesOf) do
    table.sort(some, function(p, q)
      return math.abs(p.x - riser.x) > math.abs(q.x - riser.x)
    end)
    if some[1] then
      local main = route(riser, "h", some[1], style)
      for i = 2, #some do tee(main, some[i], style) end
    end
  end
end
local function each(fixtures, key)
  local list = {}
  for _, f in ipairs(fixtures) do list[#list + 1] = f[key] end
  return list
end

-- A point drawn as a symbol of the library, beside it when off is given.
-- It gets a tag, as on the plans of the trades: L3 is the third light.
local count = {}
local function symbol(p, key, tag, scale, color, off)
  count[tag] = (count[tag] or 0) + 1
  dp.feature.set{id = p.id, name = tag .. count[tag], solve = false}
  dp.feature.style{ids = {p.id}, style = {
    point = "dot", size = 4, color = color,
    annotation = {symbol = "draftpad/" .. key, unit = "drawing",
                  size = scale, leader = off ~= nil,
                  offset = off and {off.x, off.y} or {0, 0}}}}
  return p
end
local function onto(x, y, key, tag, scale, color)
  local p, n = onWall(x, y)
  local away = scale * 0.7
  symbol(p, key, tag, scale, color, {x = n.x * away, y = n.y * away})
  p.way = n.x == 0 and "h" or "v" -- along the wall
  return p
end

-- The electricity of a room: its lights with their switch, its sockets
-- one after the other, and the cables that bring both from the riser.
local function electricity(riser, room)
  local lamp
  cable = "3 x 1.5 mm2"
  for _, l in ipairs(room.lights) do
    local p = symbol(place(l[1], l[2]), room.lamp or "electrical/light-point",
                     "L", 420, LIGHTS.color)
    route(lamp or riser, lamp and "h" or "v", p, LIGHTS)
    lamp = p
  end
  for _, s in ipairs(room.switches) do
    local key = room.twoWay and "electrical/two-way-switch" or
                "electrical/switch"
    route(onto(s[1], s[2], key, "K", 300, LIGHTS.color), "v", lamp,
          LIGHTS)
  end
  if room.detector then
    symbol(place(room.detector[1], room.detector[2]), "electrical/detector",
           "SD", 300, "#d02828")
  end
  cable = "3 x 2.5 mm2"
  local last
  for _, s in ipairs(room.sockets or {}) do
    local double = s[3] and "double-socket" or "socket-outlet-earth"
    local p = onto(s[1], s[2], "electrical/" .. double, "S", 300,
                   POWER.color)
    route(last or riser, last and last.way or "v", p, POWER)
    last = p
  end
  for _, s in ipairs(room.data or {}) do
    onto(s[1], s[2], "electrical/data-outlet", "D", 300, "#7a3fb0")
  end
  cable = nil
end


-- The walls of the flat -----------------------------------------------------

floor = {name = "Flat", axes = {}}
dp.layer.rename{layer = "Default", name = "Flat: walls"}
local A, B, C, D = point(0, 0), point(X3, 0), point(X3, Y3), point(0, Y3)
local S1, S2, N1 = point(X1, 0), point(X2, 0), point(X1, Y3)
local M1, M2, M3 = point(X1, Y1), point(X2, Y1), point(X3, Y1)
local K0, K1, KA = point(0, Y2), point(X1, Y2), point(XA, Y2)
local KB, K3 = point(XB, Y2), point(X3, Y2)
local NA, NB = point(XA, Y3), point(XB, Y3)
rule("coincident", A.id, {frame = "origin"})
for _, row in ipairs{{A, S1, S2, B}, {M1, M2, M3}, {K0, K1, KA, KB, K3},
                     {D, N1, NA, NB, C}} do
  for i = 2, #row do align("h", row[1], row[i]) end
end
for _, column in ipairs{{A, K0, D}, {S1, M1, K1, N1}, {S2, M2},
                        {KA, NA}, {KB, NB}, {B, M3, K3, C}} do
  for i = 2, #column do align("v", column[1], column[i]) end
end
local south, east = line(A, B), line(B, C)
local north, west = line(D, C), line(A, D)
local spine, front = line(S1, N1), line(M1, M3)
local back, party = line(K0, K3), line(S2, M2)
walls(OUTER, south, east, north, west)
walls(INNER, spine, front, back, party, line(KA, NA), line(KB, NB))

opening("window", south, A, 1200, 2600)
opening("window", south, S1, 900, 1600)
opening("window", south, B, -900, 1600)
opening("window", north, D, 1200, 1500)
opening("window", north, NB, -400, 600)
opening("window", north, C, -900, 1500)
opening("door", east, M3, 250, 900, "left")
opening("door", spine, M1, 250, 900, "left")
opening("opening", back, K0, 1500, 2400)
opening("door", front, M1, 500, 800, "right")
opening("door", front, M2, 500, 800, "right")
opening("door", back, K1, 300, 700, "right")
opening("door", back, KA, 400, 800, "left")
opening("door", back, KB, 400, 800, "left")
seeFaces()

-- The clear sizes, between the faces nearest to two places.
local function clear(x1, y1, x2, y2, value, x, y)
  local found = {}
  for i, p in ipairs{{x1, y1}, {x2, y2}} do
    local near
    for _, f in ipairs(floor.faces) do
      local d = across(f, p[1], p[2])
      if d and (not near or math.abs(d) < near) then
        near, found[i] = math.abs(d), f.id
      end
    end
  end
  make{type = "distance", refs = found,
       props = {value = value, leader = {x, y}}}
end
clear(150, 700, X1 - 90, 700, LIVING, 1500, 2700)
clear(X1 + 90, 300, X2 - 90, 300, BED1, X1 + 1200, 700)
clear(X2 + 90, 300, X3 - 150, 300, BED2, X2 + 1200, 700)
clear(X1 + 90, 7400, XA - 90, 7400, TOILET, X1 + 650, 7000)
clear(XA + 90, 7400, XB - 90, 7400, BATH, XA + 700, 6700)
clear(X2 + 400, 150, X2 + 400, Y1 - 90, FRONT, X2 + 900, 2900)
clear(X2 + 200, Y1 + 90, X2 + 200, Y2 - 90, HALL, X2 - 400, 4550)
clear(XB + 1600, Y2 + 90, XB + 200, Y3 - 150, BACK, XB + 700, 6800)

-- The balcony, along the living room.
local b1, b2 = point(0, -BALCONY), point(X1, -BALCONY)
align("v", A, b1)
align("v", S1, b2)
align("h", b1, b2)
size("distance", {A.id, b1.id}, BALCONY)
local slab = sides(A, S1, b2, b1, {width = 1.5})
line(along(slab.left, 0.05), along(slab.right, 0.95)) -- the railing
text("Living room", 1300, 1900)
text("Kitchen", 1000, 6500)
text("Bedroom 1", X1 + 1700, 3000)
text("Bedroom 2", X2 + 1700, 3300)
text("Bedroom 3", XB + 1100, 6100)
text("Hall", X1 + 1500, 4550)
text("Toilet", X1 + 650, 6500)
text("Bathroom", XA + 800, 6300)
text("Balcony", 2500, -600)

layer("fixtures")
local counter = box(1950, 8250, 3300, 600)
inner(counter, 0.4, 0.2, 0.53, 0.85)
inner(counter, 0.54, 0.2, 0.62, 0.85) -- to drain
local sink = {waste = at(counter, 0.46, 0.55), cold = at(counter, 0.44, 0.1),
              hot = at(counter, 0.49, 0.18)}
round(sink.waste, 40)
local dish = inner(counter, 0.18, 0.04, 0.36, 1)
line(dish.a, dish.c, THIN)
local dishwasher = {waste = at(counter, 0.27, 0.6),
                    cold = at(counter, 0.27, 0.1)}
for _, u in ipairs{0.78, 0.9} do
  round(at(counter, u, 0.3), 90)
  round(at(counter, u, 0.7), 75)
end
local fridge = box(4300, 8250, 700, 650)
line(fridge.a, fridge.c, THIN)
island(2600, 6500, 1300, 650)
dining(1400, 4050)
sofa(box(X1 - 90, 1500, 2300, 900))
box(150, 1450, 1500, 400) -- the television
island(3000, 1500, 650, 1100) -- a low table

local toilet = wc(X1 + 850, Y3 - 150)
local hands = basin(XA - 90, 6500, 450, 330)
local tub = bath(XB - 90, 7300)
local wash = basin(XA + 420, Y3 - 150, 640)
local machine = washer(XA + 1160, Y3 - 150)

bed(X2 - 90, 1800, 1600)
box(X2 - 90, 750, 420, 380)
box(X2 - 90, 2850, 420, 380)
wardrobe(X1 + 90, 1500, 2300)
bed(X3 - 150, 1800, 1400)
box(X3 - 150, 750, 420, 380)
wardrobe(X2 + 90, 1500, 2300)
bed(X3 - 150, 7450, 900)
desk(XB + 750, Y3 - 150, 1200)
wardrobe(X3 - 1000, Y2 + 90, 1500)

-- The networks --------------------------------------------------------------

layer("electricity")
local board = symbol(place(X3 - 500, Y2 - 250),
                     "electrical/distribution-board", "DB", 450, "#0a8a50")
for _, room in ipairs{
  {lights = {{1400, 4050}, {3000, 1500}}, switches = {{X1 - 90, 3750},
   {4500, 200}}, twoWay = true,
   sockets = {{X1 - 90, 3000}, {X1 - 90, 250, 2}, {600, 200, 2},
              {150, 2500, 2}, {150, 4800}}, data = {{150, 600}},
   detector = {3600, 3400}},
  {lights = {{2600, 6500}, {1900, 7500}}, switches = {{4200, Y2 + 90}},
   sockets = {{X1 - 90, 6400}, {4700, Y3 - 150}, {3300, Y3 - 150, 2},
              {900, Y3 - 150, 2}, {150, 6500, 2}}},
  {lights = {{X1 + 1500, 4400}, {X2 + 1900, 4400}},
   switches = {{X1 + 90, 5120}, {X3 - 150, 5020}}, twoWay = true,
   sockets = {{X2 + 200, Y1 + 90}}, detector = {X2, 4550}},
  {lights = {{X1 + 1700, 1800}}, switches = {{X1 + 1500, Y1 - 90}},
   sockets = {{X1 + 2300, Y1 - 90}, {X2 - 90, 3100, 2}, {X2 - 90, 500, 2},
              {X1 + 500, 150}}, data = {{X1 + 300, 150}},
   detector = {X1 + 1100, 2400}},
  {lights = {{X2 + 1700, 1800}}, switches = {{X2 + 1500, Y1 - 90}},
   sockets = {{X2 + 2300, Y1 - 90}, {X3 - 150, 3000, 2}, {X3 - 150, 600, 2},
              {X2 + 500, 150}}, data = {{X2 + 300, 150}},
   detector = {X2 + 1100, 2400}},
  {lights = {{XB + 1500, 6700}}, switches = {{XB + 1400, Y2 + 90}},
   sockets = {{X3 - 150, 6600, 2},
              {XB + 1400, Y3 - 150, 2}, {XB + 90, 7700}},
   data = {{XB + 250, Y3 - 150}}, detector = {XB + 1000, 7200}},
  {lights = {{X1 + 650, 6000}}, switches = {{X1 + 1100, Y2 + 90}}},
  {lights = {{XA + 1000, 6800}}, switches = {{XA + 1400, Y2 + 90}},
   sockets = {{XA + 1600, Y3 - 150}}},
} do electricity(board, room) end

-- The shaft is in a corner of the toilet, beside the kitchen.
layer("water")
bore = 16
local cold = symbol(place(X1 + 180, 7800), "general/target", "CW", 160,
                    COLD.color)
local hot = symbol(place(X1 + 320, 7650), "general/target", "HW", 160,
                   HOT.color)
serve(cold, COLD, {sink.cold, dishwasher.cold, toilet.cold, hands.cold,
                   wash.cold, machine.cold, tub.cold})
serve(hot, HOT, {sink.hot, hands.hot, wash.hot, tub.hot})
layer("drainage")
bore = 100
local stack = symbol(place(X1 + 200, 7480), "plumbing/stack", "WS", 260,
                     WASTE.color)
serve(stack, WASTE, {sink.waste, dishwasher.waste, toilet.waste, hands.waste,
                     wash.waste, machine.waste, tub.waste})

layer("ventilation")
bore = 125
local DUCT = {color = "#508090", width = 4}
local fan = symbol(place(X1 + 450, 7200), "hvac/fan", "F", 450, DUCT.color)
local grilles = {}
for i, g in ipairs{{2300, 7350}, {X1 + 900, 6900}, {XA + 1300, 7000}} do
  grilles[i] = symbol(place(g[1], g[2]), "hvac/exhaust-grille", "EG", 300,
                      DUCT.color)
end
serve(fan, DUCT, grilles)

dp.feature.hide{ids = aside, hidden = true}
dp.layer.setVisible{layer = "Flat: ventilation", visible = false}
dp.layer.setCurrent{layer = "Flat: walls"}
