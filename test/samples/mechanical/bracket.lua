-- Mechanical: an L bracket cut from plate, in millimeters, with rounded
-- corners, a slot and two holes.
local WIDTH, HEIGHT, ARM = 120, 100, 35
local INNER, OUTER = 18, 10 -- radii

local dashed = {line = "dash-dot", color = "#808080"}
local function make(t) return dp.feature.create(t).id end
local function point(x, y)
  return make{type = "point", anonymous = true, params = {x, y}}
end
local function line(a, b, style)
  return make{type = "line", refs = {a, b}, style = style}
end
local function rule(type, ...) return make{type = type, refs = {...}} end
local function dim(type, refs, value, x, y, more)
  local props = {value = value, leader = {x, y}}
  for k, v in pairs(more or {}) do props[k] = v end
  return make{type = type, refs = refs, props = props}
end

-- An outline of horizontal and vertical sides through {x, y, radius}
-- corners, counterclockwise. The sides are returned, side i after
-- corner i.
local function outline(corners)
  local n, into, out, sides = #corners, {}, {}, {}
  local function toward(c, d, r) -- r from corner c toward corner d
    local dx, dy = d[1] - c[1], d[2] - c[2]
    local len = math.abs(dx) + math.abs(dy)
    return c[1] + dx / len * r, c[2] + dy / len * r
  end
  for i, c in ipairs(corners) do
    local before, after = corners[(i - 2) % n + 1], corners[i % n + 1]
    into[i] = point(toward(c, before, c[3]))
    out[i] = c[3] == 0 and into[i] or point(toward(c, after, c[3]))
  end
  for i, c in ipairs(corners) do
    local j = i % n + 1
    sides[i] = line(out[i], into[j])
    rule(c[2] == corners[j][2] and "horizontal" or "vertical", sides[i])
  end
  for i, c in ipairs(corners) do
    if c[3] > 0 then
      local b, a = corners[(i - 2) % n + 1], corners[i % n + 1]
      local turn = (c[1] - b[1]) * (a[2] - c[2]) -
                   (c[2] - b[2]) * (a[1] - c[1])
      local x1, y1 = toward(c, b, c[3])
      local x2, y2 = toward(c, a, c[3])
      -- An arc goes counterclockwise: backward around an inner corner.
      local ends = turn > 0 and {into[i], out[i]} or {out[i], into[i]}
      local arc = make{type = "arc", refs = ends,
                       params = {x1 + x2 - c[1], y1 + y2 - c[2]}}
      rule("tangent", sides[(i - 2) % n + 1], arc)
      rule("tangent", sides[i], arc)
      local mx, my = x1 + x2 - 2 * c[1], y1 + y2 - 2 * c[2]
      local out = turn > 0 and -1.2 or 0.5
      dim("length", {arc}, c[3], c[1] + out * mx, c[2] + out * my)
    end
  end
  return sides
end

local s = outline{{0, 0, OUTER}, {WIDTH, 0, OUTER}, {WIDTH, ARM, OUTER},
                  {ARM, ARM, INNER}, {ARM, HEIGHT, OUTER},
                  {0, HEIGHT, OUTER}}
local bottom, right, ledge, inner, top, left = table.unpack(s)
rule("coincident", {feature = bottom, vertex = "start"}, {frame = "x-axis"})
rule("coincident", {feature = left, vertex = "start"}, {frame = "y-axis"})
dim("distance", {left, right}, WIDTH, WIDTH / 2, -30)
dim("distance", {bottom, top}, HEIGHT, -30, HEIGHT / 2)
dim("distance", {bottom, ledge}, ARM, WIDTH + 25, ARM / 2)
dim("distance", {left, inner}, ARM, ARM / 2, HEIGHT + 22)

-- The slot: two half circles and two sides.
local X1, X2, Y, R = 60, 95, 17.5, 5
local A, B = point(X1, Y), point(X2, Y)
local center = line(A, B, dashed)
rule("horizontal", center)
dim("distance", {A, bottom}, Y, 50, 9)
dim("distance", {A, left}, X1, X1 / 2, -15)
dim("length", {center}, X2 - X1, (X1 + X2) / 2, -15)
local p1, p2 = point(X1, Y + R), point(X1, Y - R)
local q1, q2 = point(X2, Y - R), point(X2, Y + R)
local e1 = make{type = "arc", refs = {p1, p2}, params = {X1, Y}}
local e2 = make{type = "arc", refs = {q1, q2}, params = {X2, Y}}
rule("coincident", {feature = e1, vertex = "center"}, A)
rule("coincident", {feature = e2, vertex = "center"}, B)
local under, over = line(p2, q1), line(q2, p1)
rule("parallel", center, under) -- so both ends are as wide
for _, l in ipairs{under, over} do
  rule("tangent", l, e1)
  rule("tangent", l, e2)
end
dim("length", {e2}, R, X2 + 12, 50)

-- The holes, one over the other in the upright.
local C, D = point(ARM / 2, 55), point(ARM / 2, 82)
rule("vertical", C, D)
dim("distance", {C, left}, ARM / 2, ARM / 4, -15)
dim("distance", {C, bottom}, 55, -15, 27)
dim("distance", {C, D}, 27, -15, 68)
for i, P in ipairs{C, D} do
  local h = make{type = "circle", refs = {P}, params = {4.5}}
  dim("length", {h}, 9, 58, 28 + 27 * i, {measure = "diameter"})
end
