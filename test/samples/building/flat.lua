-- Building: a two-room flat, in millimeters. Walls on their axes, with a
-- door or a window in most. The rooms are given by their clear sizes,
-- from face to face, so a thicker wall moves its neighbors, not the rooms.
local OUTER, INNER = 200, 100 -- the walls
local LIVING, BEDROOM, BATH = 5200, 3400, 1500 -- clear widths
local DEPTH, FRONT = 6800, 3000 -- clear depths: living room, bathroom

local function make(t) return dp.feature.create(t).id end
local function point(x, y)
  return make{type = "point", anonymous = true, params = {x, y}}
end
local function line(a, b) return make{type = "line", refs = {a, b}} end
local function rule(type, ...) return make{type = type, refs = {...}} end
local function dim(type, a, b, value, x, y)
  return make{type = type, refs = {a, b},
              props = {value = value, leader = {x, y}}}
end
local function text(s, x, y)
  return make{type = "text", props = {text = s, position = {x, y}}}
end
local function wall(l, width)
  dp.geometry.wall{ids = {l}, width = width}
  return l
end
-- What was made with a wall or an opening: a face, or a side.
local function part(type, of, side)
  for _, f in ipairs(dp.feature.list{type = type}) do
    if f.refs[1] == of and f.props.side == side then return f.id end
  end
end
local function face(l, side)
  for _, w in ipairs(dp.feature.list{type = "wall"}) do
    if w.refs[1] == l then return part("face", w.id, side) end
  end
end

-- The axes, counterclockwise: the inside is on their left.
local mid = (OUTER + INNER) / 2
local x1 = LIVING + mid
local x3 = x1 + BEDROOM + mid
local x2 = x3 - BATH - mid
local y1, y2 = FRONT + mid, DEPTH + OUTER
local A, B, C, D = point(0, 0), point(x3, 0), point(x3, y2), point(0, y2)
local south, east = line(A, B), line(B, C)
local north, west = line(C, D), line(D, A)
rule("coincident", A, {frame = "origin"})
rule("horizontal", south)
rule("horizontal", north)
rule("vertical", east)
rule("vertical", west)

-- The partitions, their ends on the walls they meet.
local E, F = point(x1, 0), point(x1, y2)
local G, H = point(x1, y1), point(x3, y1)
local I, J = point(x2, 0), point(x2, y1)
local living, bed, bath = line(E, F), line(G, H), line(I, J)
rule("coincident", E, south)
rule("coincident", F, north)
rule("coincident", G, living)
rule("coincident", H, east)
rule("coincident", I, south)
rule("coincident", J, bed)
rule("vertical", living)
rule("horizontal", bed)
rule("vertical", bath)

for _, l in ipairs{south, east, north, west} do wall(l, OUTER) end
for _, l in ipairs{living, bed, bath} do wall(l, INNER) end

dim("distance", face(west, "left"), face(living, "left"), LIVING,
    2600, 4600)
dim("distance", face(living, "right"), face(east, "left"), BEDROOM,
    7000, 6100)
dim("distance", face(bath, "right"), face(east, "left"), BATH,
    8000, 2500)
dim("distance", face(south, "left"), face(north, "left"), DEPTH,
    1000, 3400)
dim("distance", face(south, "left"), face(bed, "right"), FRONT,
    6900, 2200)

-- Doors and windows, each held at a distance from a corner of the axes:
-- its start along the wall, or its end when the corner is after it.
local function opening(kind, l, corner, side, away, width, x, y, swing)
  local made = dp.geometry.opening{wall = l, kind = kind, width = width,
                                   at = {x, y}, swing = swing}
  dim("distance", corner, part("jamb", made.id, side), away, x, y)
end
opening("door", south, E, "start", 400, 900, x1 + 850, 0, "left")
opening("door", living, E, "start", 900, 800, x1, 1300, "left")
opening("door", bed, G, "start", 300, 800, x1 + 700, y1, "left")
opening("door", bath, I, "start", 1000, 700, x2, 1350, "right")
opening("window", west, A, "end", 1200, 1800, 0, 2100)
opening("window", west, D, "start", 1200, 1800, 0, y2 - 2100)
opening("window", north, D, "end", 1500, 2400, 2700, y2)
opening("window", north, C, "start", 900, 1600, x3 - 1700, y2)
opening("window", east, B, "start", 1300, 600, x3, 1600)

text("Living room", 2100, 3400)
text("Bedroom", 6600, 5000)
text("Bath", 7750, 700)
text("Hall", 5900, 2600)
