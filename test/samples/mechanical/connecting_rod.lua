-- Mechanical: a connecting rod, in millimeters: two eyes joined by
-- tangent sides, and a pocket of the same shape in the shank.
local CENTERS = 180
local BIG, SMALL = 42, 22 -- radii of the eyes
local BIG_BORE, SMALL_BORE = 54, 24 -- diameters

local dashed = {line = "dash-dot", color = "#808080"}
local function make(t) return dp.feature.create(t).id end
local function point(x, y)
  return make{type = "point", anonymous = true, params = {x, y}}
end
local function rule(type, ...) return make{type = type, refs = {...}} end
local function dim(type, refs, value, x, y, more)
  local props = {value = value, leader = {x, y}}
  for k, v in pairs(more or {}) do props[k] = v end
  return make{type = type, refs = refs, props = props}
end

local O, P = point(0, 0), point(CENTERS, 0)
rule("coincident", O, {frame = "origin"})
local axis = make{type = "line", refs = {O, P}, style = dashed}
rule("horizontal", axis)
dim("length", {axis}, CENTERS, CENTERS / 2, -70)

-- Two arcs around a and b and their common tangents, as one outline.
local function link(a, xa, ra, b, xb, rb)
  local c = (ra - rb) / (xb - xa) -- the cosine to the tangent points
  local s = math.sqrt(1 - c * c)
  local at, ab = point(xa + ra * c, ra * s), point(xa + ra * c, -ra * s)
  local bt, bb = point(xb + rb * c, rb * s), point(xb + rb * c, -rb * s)
  local left = make{type = "arc", refs = {at, ab}, params = {xa, 0}}
  local right = make{type = "arc", refs = {bb, bt}, params = {xb, 0}}
  rule("coincident", {feature = left, vertex = "center"}, a)
  rule("coincident", {feature = right, vertex = "center"}, b)
  for _, l in ipairs{make{type = "line", refs = {at, bt}},
                     make{type = "line", refs = {ab, bb}}} do
    rule("tangent", l, left)
    rule("tangent", l, right)
  end
  return left, right
end

local left, right = link(O, 0, BIG, P, CENTERS, SMALL)
dim("length", {left}, BIG, -60, 45)
dim("length", {right}, SMALL, CENTERS + 30, 35)
local big = make{type = "circle", refs = {O}, params = {BIG_BORE / 2}}
local small = make{type = "circle", refs = {P}, params = {SMALL_BORE / 2}}
dim("length", {big}, BIG_BORE, -60, -45, {measure = "diameter"})
dim("length", {small}, SMALL_BORE, CENTERS + 30, -35,
    {measure = "diameter"})

-- The pocket, its ends on the axis.
local x1, r1, x2, r2 = 68, 14, 138, 8
local Q, R = point(x1, 0), point(x2, 0)
rule("coincident", Q, axis)
rule("coincident", R, axis)
dim("distance", {O, Q}, x1, x1 / 2, -52)
dim("distance", {R, P}, CENTERS - x2, (x2 + CENTERS) / 2, -52)
local wide, narrow = link(Q, x1, r1, R, x2, r2)
dim("length", {wide}, r1, x1 - 8, 50)
dim("length", {narrow}, r2, x2 + 6, 42)
