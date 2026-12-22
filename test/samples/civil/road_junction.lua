-- Civil engineering: a side road joining a main road at an angle, in
-- meters: center lines, carriageway edges, the kerb returns tangent to
-- both roads, and a footway around them.
dp.document.setUnit{unit = "m"}
local MAIN, SIDE = 7.0, 5.5 -- the widths
local ANGLE = 70 -- degrees, from the main road to the side road
local RIGHT, LEFT, FOOTWAY = 8, 12, 2 -- the kerb radii; the footway
local REACH, LENGTH = 35, 40 -- each way on the main road; up the side one

local function make(t) return dp.feature.create(t).id end
local function point(x, y)
  return make{type = "point", anonymous = true, params = {x, y}}
end
local function line(a, b, style)
  return make{type = "line", refs = {a, b}, style = style}
end
local function rule(type, ...) return make{type = type, refs = {...}} end
local function dim(type, refs, value, x, y)
  return make{type = type, refs = refs,
              props = {value = value, leader = {x, y}}}
end
local function text(s, x, y)
  return make{type = "text", props = {text = s, position = {x, y}}}
end

-- The center lines, crossing at the origin.
local center = {line = "dash-dot", color = "#808080"}
local t = math.rad(ANGLE)
local ux, uy = math.cos(t), math.sin(t) -- along the side road
local O = point(0, 0)
rule("coincident", O, {frame = "origin"})
local W, E = point(-REACH, 0), point(REACH, 0)
local N = point(LENGTH * ux, LENGTH * uy)
local west, east = line(O, W, center), line(O, E, center)
local side = line(O, N, center)
rule("horizontal", west)
rule("horizontal", east)
dim("length", {west}, REACH, -REACH / 2, -12)
dim("length", {east}, REACH, REACH / 2, -12)
dim("angle", {east, side}, ANGLE, 6, 4)
dim("length", {side}, LENGTH, LENGTH * ux - 14, LENGTH * uy / 2 + 8)

-- The far edge of the main road, and the footway along it.
local function along(y)
  local a, b = point(-REACH, y), point(REACH, y)
  local l = line(a, b)
  rule("vertical", W, a)
  rule("vertical", E, b)
  rule("horizontal", l)
  return l
end
local far, walk = along(-MAIN / 2), along(-MAIN / 2 - FOOTWAY)
dim("distance", {O, far}, MAIN / 2, -10, -MAIN / 4)
dim("distance", {far, walk}, FOOTWAY, -18, -MAIN / 2 - 1)

-- One side of the junction: s is 1 on the right of the side road, -1 on
-- its left. An edge of the main road, an arc, an edge of the side road,
-- at a given distance from the center lines.
local function corner(s, h, w, r)
  -- The center of the arc is r inside both edges.
  local cy = h + r
  local cx = (cy * ux + s * (w + r)) / uy
  local nx, ny = -s * uy, s * ux -- from the center to the side road
  local T1 = point(cx, h)
  local T2 = point(cx + r * nx, cy + r * ny)
  local K = point(s * REACH, h)
  local far = LENGTH
  local S = point(far * ux + s * w * uy, far * uy - s * w * ux)
  local main, up = line(K, T1), line(T2, S)
  local arc = make{type = "arc", refs = s > 0 and {T2, T1} or {T1, T2},
                   params = {cx, cy}}
  rule("horizontal", main)
  rule("vertical", K, s > 0 and E or W)
  rule("parallel", side, up)
  rule("tangent", main, arc)
  rule("tangent", up, arc)
  local cross = line(N, S, center)
  rule("orthogonal", side, cross)
  -- Where the radius is written: halfway to the middle of the arc.
  local mx, my = nx, ny - 1
  local half = r / 2 / math.sqrt(mx * mx + my * my)
  return main, up, arc, cx + mx * half, cy + my * half
end
for _, c in ipairs{{1, RIGHT}, {-1, LEFT}} do
  local s, r = c[1], c[2]
  local main, up, arc, rx, ry = corner(s, MAIN / 2, SIDE / 2, r)
  dim("distance", {O, main}, MAIN / 2, s * 24, MAIN / 4)
  dim("distance", {N, up}, SIDE / 2, LENGTH * ux + s * 5,
      LENGTH * uy + 3)
  dim("length", {arc}, r, rx, ry)
  -- The footway follows the kerb: the same center, a smaller radius.
  local back, rise, inner = corner(s, MAIN / 2 + FOOTWAY,
                                   SIDE / 2 + FOOTWAY, r - FOOTWAY)
  rule("coincident", {feature = inner, vertex = "center"},
       {feature = arc, vertex = "center"})
  dim("distance", {main, back}, FOOTWAY, s * 30, MAIN / 2 + 1)
end
text("Main road", -28, 0)
text("Side road", 0.65 * LENGTH * ux, 0.65 * LENGTH * uy)
