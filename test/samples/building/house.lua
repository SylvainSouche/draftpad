-- Building: a family house, in millimeters: a basement, a ground floor and
-- an upper floor, one above the other. Each floor has its layers: the
-- walls, the fixtures, the electricity, the water, the drainage and the
-- heating. Show and hide them in Layers: at first the ground floor shows,
-- without its heating.
--
-- The floors share their axes: a dimension of the plan moves the walls of
-- all three, and what is in them follows: a fixture keeps its place on its
-- wall, a pipe goes from its riser to its fixture, wherever they are.
-- @impl 0f87-6b31-5922-711d
local WEST, HALL, EAST = 5200, 2200, 5000 -- between axes, along the front
local FRONT, WET, BACK = 3800, 1700, 4500 -- between axes, front to back
local LOBBY = 2000 -- the depth of the room behind the front door
local OUTER, BEARING, PARTITION = 300, 200, 100 -- the walls
local STEPS = 16 -- from a floor to the next, in two flights

local X1, X2 = WEST, WEST + HALL
local X3 = X2 + EAST
local Y1, Y2 = FRONT, FRONT + WET
local Y3 = Y2 + BACK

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
local function shower(x, y, width, depth)
  local b = box(x, y, width, depth)
  line(b.a, b.c, THIN)
  line(b.b, b.d, THIN)
  b.waste = at(b, 0.5, 0.5)
  round(b.waste, 60)
  b.cold, b.hot = at(b, 0.4, 0.05), at(b, 0.6, 0.05)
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
local function shelves(x, y, width, depth)
  local b = box(x, y, width, depth or 350)
  line(b.a, b.c, THIN)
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

-- The stairs, between the walls of the hall and against the back one: a
-- flight on each side of a landing.
local function stairs(up, down)
  local _, _, west = onWall(X1 + 200, Y3 - 300)
  local _, _, east = onWall(X2 - 200, Y3 - 300)
  local _, _, north = onWall((X1 + X2) / 2 + 700, Y3 - 200)
  local x, y = X1 + BEARING / 2, Y3 - OUTER / 2
  local w, depth = HALL - BEARING, 3250
  local a, b = point(x, y), point(x + w, y)
  local c, d = point(x + w, y - depth), point(x, y - depth)
  for _, on in ipairs{{a, west}, {a, north}, {b, east}, {b, north},
                      {c, east}, {d, west}} do
    rule("coincident", on[1].id, on[2].id)
  end
  align("h", c, d)
  size("distance", {b.id, c.id}, depth)
  local s = sides(a, b, c, d, THIN)
  local landing = 0.32
  local well = inner(s, 0.48, landing, 0.52, 1)
  rung(s, landing)
  local flights = {{s.left, well.left, 1}, {s.right, well.right, 0}}
  for i = 1, STEPS / 2 - 1 do
    local v = landing + (1 - landing) * i / (STEPS / 2)
    for _, f in ipairs(flights) do
      local p = along(f[1], f[3] == 1 and 1 - v or v)
      local q = point(f[2].a.x, p.y)
      align("h", p, q)
      rule("coincident", q.id, f[2].id)
      line(p, q, THIN)
    end
  end
  -- The way up: an arrow from the first step to the last.
  local path = {at(s, 0.76, 0.97), at(s, 0.76, 0.16), at(s, 0.24, 0.16),
                at(s, 0.24, 0.94)}
  for i = 1, 3 do line(path[i], path[i + 1], THIN) end
  line(at(s, 0.21, 0.91), path[4], THIN)
  line(at(s, 0.27, 0.91), path[4], THIN)
  if up then text(up, X2 - 750, Y3 - 3750) end
  if down then text(down, X1 + 250, Y3 - 3750) end
end

-- Networks ------------------------------------------------------------------

local COLD = {color = "#1f6fd0", width = 2}
local HOT = {color = "#d02828", width = 2}
local WASTE = {color = "#7a5230", width = 3}
local FLOW = {color = "#e07a10", width = 1.5}
local RETURN = {color = "#7a3fb0", width = 1.5, line = "dash"}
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

-- The radiators of a floor, each under a window, and their pipes.
local function heating(flow, back, places)
  bore = 16
  local ins, outs = {}, {}
  for _, r in ipairs(places) do
    local b = box(r[1], r[2], r[3] or 1000, 110)
    for i = 1, 4 do
      line(along(b.back, i / 5), along(b.front, 1 - i / 5), THIN)
    end
    ins[#ins + 1], outs[#outs + 1] = at(b, 0.1, 1), at(b, 0.9, 0.1)
  end
  serve(flow, FLOW, ins)
  serve(back, RETURN, outs)
end

-- The basement --------------------------------------------------------------

floor = {name = "Basement", axes = {}}
dp.layer.rename{layer = "Default", name = "Basement: walls"}

-- The points the axes of every floor go through.
local A, B, C, D = point(0, 0), point(X3, 0), point(X3, Y3), point(0, Y3)
local S1, S2 = point(X1, 0), point(X2, 0)
local N1, N2 = point(X1, Y3), point(X2, Y3)
local W1, W2 = point(0, Y1), point(0, Y2)
local H11, H12, H21, H22 = point(X1, Y1), point(X1, Y2), point(X2, Y1),
                           point(X2, Y2)
local E1, E2 = point(X3, Y1), point(X3, Y2)
local L1, L2 = point(X1, LOBBY), point(X2, LOBBY)
rule("coincident", A.id, {frame = "origin"})
for _, row in ipairs{{A, S1, S2, B}, {W1, H11, H21, E1}, {W2, H12, H22, E2},
                     {D, N1, N2, C}, {L1, L2}} do
  for i = 2, #row do align("h", row[1], row[i]) end
end
for _, column in ipairs{{A, W1, W2, D}, {S1, L1, H11, H12, N1},
                        {S2, L2, H21, H22, N2}, {B, E1, E2, C}} do
  for i = 2, #column do align("v", column[1], column[i]) end
end

-- The dimensions of the plan: constraints below, annotations above.
local function dimensions(drive)
  local function dim(p, q, value, x, y)
    make{type = "distance", refs = {p.id, q.id},
         props = {value = drive and value or nil,
                  constraint = drive, leader = {x, y}}}
  end
  dim(A, S1, WEST, X1 / 2, -1300)
  dim(S1, S2, HALL, (X1 + X2) / 2, -1300)
  dim(S2, B, EAST, (X2 + X3) / 2, -1300)
  dim(B, E1, FRONT, X3 + 1300, Y1 / 2)
  dim(E1, E2, WET, X3 + 1300, (Y1 + Y2) / 2)
  dim(E2, C, BACK, X3 + 1300, (Y2 + Y3) / 2)
  if drive then dim(S1, L1, LOBBY, X1 - 900, LOBBY / 2) end
  -- The whole of it, which only shows what it measures.
  drive = false
  dim(A, B, nil, X3 / 2, -2300)
  dim(A, D, nil, -1500, Y3 / 2)
end

-- The walls every floor has: all but what is in its wet rooms.
local function shell()
  local w = {south = line(A, B), east = line(B, C), north = line(D, C),
             west = line(A, D), left = line(S1, N1), right = line(S2, N2),
             back = line(W2, H12), front2 = line(H21, E1),
             back2 = line(H22, E2), lobby = line(L1, L2)}
  walls(OUTER, w.south, w.east, w.north, w.west)
  walls(BEARING, w.left, w.right)
  walls(PARTITION, w.back, w.front2, w.back2, w.lobby)
  return w
end

local w = shell()
dimensions(true)
opening("window", w.south, A, 1000, 800)
opening("window", w.south, A, 3200, 800)
opening("window", w.south, B, -1800, 800)
opening("window", w.west, D, -2000, 800)
opening("window", w.north, D, 2200, 800)
opening("window", w.north, C, -1800, 800)
opening("door", w.left, H12, -1500, 900, "left")
opening("door", w.left, H12, 150, 800, "left")
opening("door", w.right, H21, -500, 900, "right")
opening("door", w.right, H21, 400, 800, "right")
opening("door", w.right, H22, 150, 800, "right")
opening("door", w.lobby, L1, 700, 800, "left")
text("Games room", 1500, 4400)
text("Laundry", 1500, 7900)
text("Workshop", 9000, 2600)
text("Wine cellar", 11200, 4600)
text("Plant room", 10300, 6400)
text("Electrical room", 6500, 1750)
text("Hall", 5900, 4300)

layer("fixtures")
seeFaces()
stairs("Up")
local table1 = island(2700, 2000, 2740, 1525) -- table tennis
rung(table1, 0.5)
line(along(table1.back, 0.5), along(table1.front, 0.5), THIN)
sofa(box(2200, 5350, 2000, 850))
local machine, dryer = washer(700, 5650), washer(1400, 5650)
local tub = basin(2300, 5650, 700, 550)
box(1500, 9800, 2400, 600) -- to fold and iron
local freezer = box(4100, 9800, 1200, 700)
line(freezer.a, freezer.c, THIN)
box(12200, 1500, 2000, 700) -- the bench
shelves(9300, 3700, 2400, 500)
shelves(12200, 4650, 1300)
shelves(10200, 5400, 2600)
shelves(10200, 3900, 2600)
local boiler = box(8400, 9800, 600, 600)
text("Boiler", 8150, 8900)
local tank = place(9900, 9300)
round(tank, 350)
round(tank, 280)
text("Hot water, 300 l", 9200, 8500)
local expansion = place(11000, 9400)
round(expansion, 220)
text("Expansion", 10600, 8850)
local board = box(7250, 1000, 800, 250)

layer("electricity")
local riser = {}
riser.power = symbol(place(7000, 2250), "electrical/junction-box",
                     "JB", 300, "#0a8a50")
local supply = symbol(at(board, 0.5, 0.5), "electrical/distribution-board",
                      "DB", 600, "#0a8a50",
                      {x = -600, y = 0})
cable = "5 x 16 mm2"
route(supply, "h", riser.power, {color = "#0a8a50", width = 3})
local meter = onto(5700, 200, "electrical/circuit-breaker", "CB",
                   400, "#0a8a50")
route(meter, "v", supply, {color = "#0a8a50", width = 3})
local earth = onto(7000, 200, "electrical/earth", "E", 400, "#0a8a50")
cable = "1 x 25 mm2"
route(earth, "v", supply, {color = "#50a010", width = 1.5, line = "dash"})
local TUBE = "electrical/fluorescent-lamp"
for _, room in ipairs{
  {lights = {{1600, 2800}, {3900, 2800}}, switches = {{5050, 4300}},
   sockets = {{5050, 1900}, {3000, 200, 2}, {200, 1200}, {200, 4000, 2}},
   data = {{200, 2600}}, detector = {2700, 3700}},
  {lights = {{2700, 6900}}, switches = {{5050, 6650}},
   sockets = {{5050, 7700}, {3400, 9800, 2}, {1700, 9800, 2}, {200, 7000},
              {1050, 5600, 2}}, lamp = TUBE},
  {lights = {{9800, 1900}}, switches = {{7550, 2100}},
   sockets = {{7550, 700}, {9500, 200, 2}, {12200, 900, 2}, {12200, 2200, 2}},
   lamp = TUBE, detector = {8600, 1200}},
  {lights = {{9900, 4650}}, switches = {{7550, 5250}}},
  {lights = {{9900, 7000}}, switches = {{7550, 6600}},
   sockets = {{7550, 7800}, {9000, 9800, 2}, {12200, 7600}}, lamp = TUBE,
   detector = {11300, 7000}},
  {lights = {{6200, 1000}}, switches = {{5350, 1700}}},
  {lights = {{6300, 3200}, {6300, 5300}}, switches = {{5350, 2300},
   {5350, 5550}}, twoWay = true, sockets = {{7250, 3650}},
   detector = {6300, 6300}},
} do electricity(riser.power, room) end

layer("water")
bore = 32
-- The main, from the street, and what is on it.
local entry = onWall(12200, 8000)
local split = point(entry.x - 1800, entry.y)
align("h", entry, split)
size("distance", {entry.id, split.id}, 1800)
local main = run(entry, split, COLD)
for i, on in ipairs{"gate-valve", "water-meter", "pressure-reducer",
                    "check-valve"} do
  symbol(along(main, i / 5), "plumbing/" .. on, "V", 300,
         COLD.color)
end
text("From the street", 11350, 7450)
-- Two shafts go up the house: by the laundry, and by the wine cellar.
local shaft = {
  west = {cold = place(3700, 5700), hot = place(3850, 5820)},
  east = {cold = place(7650, 5330), hot = place(7800, 5230)}}
local function risers(set)
  symbol(set.cold, "general/target", "CW", 160, COLD.color)
  symbol(set.hot, "general/target", "HW", 160, HOT.color)
end
risers(shaft.west)
risers(shaft.east)
bore = 28
local cold = route(split, "v", shaft.west.cold, COLD)
bore = 22
-- The hot water leaves the tank, which the main fills.
local filled = point(split.x, tank.y)
align("v", split, filled)
align("h", filled, tank)
run(split, filled, COLD)
run(filled, tank, COLD)
symbol(tank, "plumbing/water-heater", "WH", 400, HOT.color)
local leaves = point(tank.x, shaft.west.hot.y)
align("v", tank, leaves)
align("h", leaves, shaft.west.hot)
run(tank, leaves, HOT)
local hot = run(leaves, shaft.west.hot, HOT)
-- The cold main passes the east shaft after its corner.
local bend = point(shaft.east.cold.x, shaft.west.cold.y)
align("v", shaft.east.cold, bend)
align("h", shaft.west.cold, bend)
run(bend, shaft.east.cold, COLD)
tee(hot, shaft.east.hot, HOT)
bore = 16
serve(shaft.west.cold, COLD, {tub.cold, machine.cold})
serve(shaft.west.hot, HOT, {tub.hot})

layer("drainage")
bore = 125
-- The collector, under the hall, out to the sewer in the street.
local top = symbol(place(5700, 6350), "plumbing/rodding-eye", "RE",
                   300, WASTE.color)
local sewer = point(top.x, -3300)
align("v", top, sewer)
size("distance", {sewer.id, w.south.id}, 3300)
local collector = run(top, sewer, WASTE)
symbol(sewer, "plumbing/inspection-chamber", "IC", 600,
       WASTE.color)
text("To the sewer", 6900, -3300)
shaft.west.waste = symbol(place(3500, 5980), "plumbing/stack", "WS", 260,
                          WASTE.color)
shaft.east.waste = symbol(place(8100, 5080), "plumbing/stack", "WS", 260,
                          WASTE.color)
bore = 100
tee(collector, shaft.west.waste, WASTE)
tee(collector, shaft.east.waste, WASTE)
bore = 50
local gullies = {}
for _, g in ipairs{{2700, 8300}, {8900, 7500}} do
  gullies[#gullies + 1] = symbol(place(g[1], g[2]), "plumbing/floor-drain",
                                 "FD", 300, WASTE.color)
end
serve(shaft.west.waste, WASTE, {tub.waste, machine.waste, gullies[1]})
serve(shaft.east.waste, WASTE, {gullies[2]})

layer("heating")
shaft.flow, shaft.back = place(7180, 5600), place(7060, 5480)
bore = 28
local out, home = at(boiler, 0.3, 1), at(boiler, 0.7, 1)
symbol(place(8400, 9550), "hvac/boiler", "BO", 400, FLOW.color)
route(out, "v", shaft.flow, FLOW)
route(home, "v", shaft.back, RETURN)
local swell = route(expansion, "h", home, RETURN)
symbol(along(swell, 0.8), "plumbing/pump", "PU", 260, RETURN.color)
heating(shaft.flow, shaft.back, {{1400, 200}, {3600, 200}, {200, 7600},
                                 {10200, 200}})

-- The floors above ----------------------------------------------------------

-- A point of this floor over one of the basement.
local function above(p)
  local q = point(p.x, p.y)
  rule("coincident", q.id, p.id)
  return q
end
-- The risers of a floor: those of the basement, going on.
local function rise(set)
  local up = {cold = above(set.cold), hot = above(set.hot)}
  risers(up)
  return up
end
local function stack(set)
  return symbol(above(set.waste), "plumbing/stack", "WS", 260,
                WASTE.color)
end
local function plumb(wet)
  layer("water")
  bore = 16
  for _, side in ipairs{"west", "east"} do
    local fixtures = wet[side]
    local up = rise(shaft[side])
    serve(up.cold, COLD, each(fixtures, "cold"))
    serve(up.hot, HOT, each(fixtures, "hot"))
  end
  layer("drainage")
  bore = 100
  for _, side in ipairs{"west", "east"} do
    local fixtures = wet[side]
    serve(stack(shaft[side]), WASTE, each(fixtures, "waste"))
  end
end
local function wire(rooms)
  layer("electricity")
  local up = symbol(above(riser.power), "electrical/junction-box",
                    "JB", 300, "#0a8a50")
  for _, room in ipairs(rooms) do electricity(up, room) end
end
local function warm(places)
  layer("heating")
  heating(above(shaft.flow), above(shaft.back), places)
  symbol(onWall(5350, 4600), "hvac/thermostat", "TH", 260,
         FLOW.color, {x = 260, y = 0})
end

-- The ground floor.
floor = {name = "Ground floor", axes = {}}
layer("walls")
w = shell()
local P1, P2 = point(X2 + 1500, Y1), point(X2 + 1500, Y2)
align("h", H21, P1)
align("h", H22, P2)
align("v", P1, P2)
size("distance", {H21.id, P1.id}, 1500)
walls(PARTITION, line(P1, P2))
dimensions(false)
opening("door", w.south, S1, 550, 1000, "left")
opening("door", w.lobby, L1, 600, 900, "left")
opening("opening", w.left, H12, -2000, 1400)
opening("door", w.left, H12, 150, 800, "left")
opening("opening", w.back, W2, 1300, 2000)
opening("door", w.right, H21, 450, 700, "left")
opening("door", w.front2, E1, -1200, 800, "right")
opening("door", w.right, H21, -500, 900, "right")
opening("door", w.right, H22, 150, 800, "right")
opening("window", w.south, A, 1000, 2600)
opening("window", w.west, A, 1800, 1800)
opening("window", w.west, D, -1400, 1400)
opening("window", w.north, D, 1200, 1800)
opening("window", w.north, N1, 600, 900)
opening("window", w.north, C, -1500, 2000)
opening("window", w.east, C, -1500, 1400)
opening("window", w.east, E2, -500, 600)
opening("window", w.east, B, 1200, 1200)
opening("window", w.south, B, -1500, 2000)
text("Living room", 2000, 4700)
text("Kitchen", 3700, 8600)
text("Lobby", 6100, 500)
text("Hall", 5900, 4300)
text("Toilet", 7900, 4150)
text("Shower room", 11450, 4500)
text("Bedroom 1", 10800, 2300)
text("Study", 10500, 6900)

layer("fixtures")
seeFaces()
stairs("Up", "Down")
-- The kitchen: a counter under the window, a tall fridge beside it.
local counter = box(2100, 9800, 3700, 600)
local bowl = inner(counter, 0.3, 0.2, 0.42, 0.85)
inner(counter, 0.43, 0.2, 0.52, 0.85) -- to drain
local sink = {waste = at(counter, 0.36, 0.55), cold = at(counter, 0.34, 0.1),
              hot = at(counter, 0.38, 0.16)}
round(sink.waste, 40)
local dish = inner(counter, 0.53, 0.04, 0.69, 1)
line(dish.a, dish.c, THIN)
local dishwasher = {waste = at(counter, 0.61, 0.6),
                    cold = at(counter, 0.61, 0.1)}
for _, u in ipairs{0.77, 0.87} do
  round(at(counter, u, 0.3), 90)
  round(at(counter, u, 0.7), 75)
end
local fridge = box(4600, 9800, 700, 680)
line(fridge.a, fridge.c, THIN)
box(200, 6600, 1300, 600) -- a sideboard, with the oven
dining(2600, 7300)
-- The living room.
box(4300, 5400, 1300, 400) -- the television
sofa(box(5050, 1200, 1700, 850))
sofa(island(900, 4100, 900, 850))
island(2700, 2000, 1200, 700) -- a low table
shelves(200, 1050, 1300)
wardrobe(7250, 1000, 1500, 450) -- the coats
local toilet = wc(8400, 5400)
local hands = basin(8400, 3900, 450, 330)
local wash1, wc1 = basin(11600, 5400, 900), wc(10500, 5400)
local shower1 = shower(9000, 4650, 1400, 900)
bed(9200, 3700, 1600)
box(10190, 3700, 350, 350)
wardrobe(7550, 1150, 1900)
desk(12200, 3150, 1000)
desk(9400, 9800, 1700)
sofa(box(10700, 5600, 2000, 900))
shelves(7550, 8300, 2400)
shelves(12200, 6300, 1200)

wire{
  {lights = {{2600, 3000}, {2600, 1300}}, switches = {{5050, 3750},
   {3700, 5400}}, twoWay = true, sockets = {{5050, 400}, {4300, 200, 2},
   {500, 200, 2}, {200, 1500}, {200, 4600, 2}, {700, 5400}},
   data = {{4800, 5400}}, detector = {3700, 3300}},
  {lights = {{2600, 7300}, {2100, 8900}}, switches = {{5050, 6650}},
   sockets = {{5050, 7600}, {4600, 9800}, {3400, 9800, 2}, {700, 9800, 2},
              {200, 9000}, {200, 6000, 2}}},
  {lights = {{6250, 1450}}, switches = {{5350, 1500}}},
  {lights = {{6300, 3200}, {6300, 5300}}, switches = {{5350, 5550},
   {5350, 2050}}, twoWay = true, sockets = {{7250, 3650}},
   detector = {6300, 6300}},
  {lights = {{8300, 4550}}, switches = {{7550, 5250}}},
  {lights = {{10700, 4700}}, switches = {{11400, 3900}},
   sockets = {{12200, 5250}}},
  {lights = {{9900, 1500}}, switches = {{7550, 2350}},
   sockets = {{8400, 3700}, {10500, 3700, 2}, {12200, 2600, 2},
              {12000, 200}, {9000, 200, 2}}, data = {{12200, 3500}},
   detector = {11300, 1000}},
  {lights = {{9900, 7300}}, switches = {{7550, 6600}},
   sockets = {{7550, 7000}, {8300, 9800, 2}, {10200, 9800, 2},
              {12200, 9400}, {12000, 5600, 2}}, data = {{9700, 9800}},
   detector = {11300, 8600}},
}
plumb{west = {sink, dishwasher}, east = {toilet, hands, wash1, wc1, shower1}}
warm{{2300, 200, 1800}, {200, 2700}, {200, 7900}, {10000, 200, 1400},
     {12200, 1800}, {10700, 9800, 1400}, {12200, 7700}}

-- The upper floor.
floor = {name = "Upper floor", axes = {}}
layer("walls")
w = shell()
local Q1, Q2 = point(2700, Y1), point(2700, Y2)
align("h", W1, Q1)
align("h", W2, Q2)
align("v", Q1, Q2)
size("distance", {W1.id, Q1.id}, 2700)
local front1, dressing = line(W1, H11), line(Q1, Q2)
walls(PARTITION, front1, dressing)
dimensions(false)
opening("door", w.lobby, L1, 700, 700, "left")
opening("door", w.left, H11, -400, 900, "left")
opening("opening", front1, H11, -900, 900)
opening("door", dressing, Q1, 250, 700, "right")
opening("door", w.left, H12, 150, 800, "left")
opening("door", w.right, H21, -500, 900, "right")
opening("door", w.right, H21, 450, 800, "right")
opening("door", w.right, H22, 150, 800, "right")
opening("window", w.south, A, 1200, 2400)
opening("window", w.west, A, 1300, 1200)
opening("window", w.west, W1, 500, 600)
opening("window", w.west, D, -1200, 1200)
opening("window", w.north, D, 1500, 2000)
opening("window", w.north, N1, 600, 900)
opening("window", w.north, C, -1500, 2000)
opening("window", w.east, C, -1500, 1200)
opening("window", w.east, E2, -500, 600)
opening("window", w.east, B, 1200, 1200)
opening("window", w.south, B, -1500, 2000)
opening("window", w.south, S1, 800, 600)
text("Bedroom 2", 3100, 900)
text("Bathroom 1", 1150, 4100)
text("Dressing", 4100, 4500)
text("Bedroom 3", 3600, 7300)
text("Toilet", 6450, 1300)
text("Landing", 5900, 4300)
text("Bedroom 4", 9200, 900)
text("Bathroom 2", 9000, 4400)
text("Bedroom 5", 8700, 6800)

layer("fixtures")
seeFaces()
stairs(nil, "Down")
bed(1700, 3700, 1700)
box(560, 3700, 450, 380)
box(2850, 3700, 450, 380)
wardrobe(5050, 1200, 1900)
local shower2 = shower(700, 5400, 900, 900)
local wc2, wash2 = wc(1500, 5400), basin(2200, 5400, 700)
wardrobe(3900, 5400, 2200)
bed(1300, 5600, 1400)
box(2350, 5600, 400, 380)
wardrobe(5050, 8300, 2400)
desk(2300, 9800, 1500)
shelves(200, 9100, 1100)
local wc3, hands3 = wc(5350, 1250), basin(7250, 700, 450, 330)
bed(10300, 3700, 1400)
box(9350, 3700, 400, 380)
wardrobe(7550, 1150, 1900)
desk(12200, 3000, 1100)
local wc4, twin = wc(8800, 5400), basin(10000, 5400, 700)
local twin2 = basin(10800, 5400, 700)
local tub4 = bath(11200, 3900)
bed(10800, 5600, 1400)
box(9850, 5600, 400, 380)
wardrobe(7550, 8300, 2400)
desk(9600, 9800, 1500)
shelves(12200, 6300, 1100)

wire{
  {lights = {{2600, 1900}}, switches = {{5050, 3650}},
   sockets = {{5050, 2300}, {4300, 200, 2}, {500, 200, 2}, {200, 3300},
              {600, 3700, 2}, {2900, 3700, 2}}, data = {{4000, 200}},
   detector = {3900, 1900}},
  {lights = {{3900, 4500}, {1500, 4500}}, switches = {{5050, 4000}},
   sockets = {{2650, 5250}}},
  {lights = {{2600, 7600}}, switches = {{5050, 6650}},
   sockets = {{5050, 7000}, {4600, 9800, 2}, {1000, 9800, 2}, {200, 7000},
              {350, 5600}, {2500, 5600, 2}}, data = {{3000, 9800}},
   detector = {3800, 8300}},
  {lights = {{6300, 1000}}, switches = {{6800, 1900}}},
  {lights = {{6300, 3200}, {6300, 5300}}, switches = {{5350, 5550},
   {5350, 3550}}, twoWay = true, sockets = {{7250, 3650}},
   detector = {6300, 6300}},
  {lights = {{9900, 1900}}, switches = {{7550, 2350}},
   sockets = {{7550, 3600}, {9350, 3700, 2}, {12200, 3400},
              {12200, 2600, 2}, {12000, 200}, {9000, 200, 2}},
   data = {{12200, 900}}, detector = {11300, 1000}},
  {lights = {{9400, 4600}, {11200, 4700}}, switches = {{7550, 5250}},
   sockets = {{10400, 5400, 2}}},
  {lights = {{9900, 7600}}, switches = {{7550, 6600}},
   sockets = {{7550, 7000}, {8700, 9800, 2}, {10500, 9800, 2},
              {12200, 9400}, {12200, 5900}, {9900, 5600, 2}},
   data = {{10200, 9800}}, detector = {11300, 8600}},
}
plumb{west = {shower2, wc2, wash2}, east = {wc3, hands3, wc4, twin, twin2,
                                            tub4}}
for _, side in ipairs{"west", "east"} do
  local pipe = above(shaft[side].waste)
  local vent = point(pipe.x, pipe.y + 900)
  align("v", pipe, vent)
  size("distance", {pipe.id, vent.id}, 900)
  run(pipe, vent, WASTE)
  symbol(vent, "plumbing/vent", "AV", 300, WASTE.color)
end
warm{{2400, 200, 1600}, {200, 1900}, {200, 8200}, {10000, 200, 1400},
     {12200, 1800}, {10700, 9800, 1400}, {12200, 7900}, {12200, 4700, 500}}

-- What shows at first -------------------------------------------------------

dp.feature.hide{ids = aside, hidden = true}
for _, l in ipairs(dp.tab.list().tabs[1].layers) do
  local shows = l.name:find("^Ground") ~= nil and
                not l.name:find("heating")
  dp.layer.setVisible{layer = l.id, visible = shows}
end
dp.layer.setCurrent{layer = "Ground floor: walls"}
