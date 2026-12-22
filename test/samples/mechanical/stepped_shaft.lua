-- Mechanical: a stepped shaft, in millimeters: seats of given diameters
-- and lengths, symmetric about the axis, chamfered ends and a keyway.
local SEATS = { -- diameter, length
  {25, 30}, {30, 18}, {40, 62}, {30, 18}, {20, 40},
}
local CHAMFER = 1.5
local KEY = {length = 36, width = 12}

local dashed = {line = "dash-dot", color = "#808080"}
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

local axis = {frame = "x-axis"}
local up, down = {}, {}
-- A point of the profile and its mirror image, joined to the last ones.
local function add(x, r)
  local i = #up + 1
  up[i], down[i] = point(x, r), point(x, -r)
  rule("symmetric", up[i], down[i], axis)
  if i > 1 then
    line(down[i - 1], down[i])
    return line(up[i - 1], up[i])
  end
end

local total = 0
for _, s in ipairs(SEATS) do total = total + s[2] end
local x, tops = 0, {}
add(0, SEATS[1][1] / 2 - CHAMFER)
rule("vertical", up[1], {frame = "origin"})
for i, s in ipairs(SEATS) do
  local r, first, last = s[1] / 2, i == 1, i == #SEATS
  local from = first and add(x + CHAMFER, r) or add(x, r)
  if not first then rule("vertical", from) end
  if first then
    dim("dx", {up[1], up[2]}, CHAMFER, -12, 24)
    dim("dy", {up[1], up[2]}, CHAMFER, -12, 12)
  end
  local a, b = up[#up], down[#down]
  tops[i] = add(last and x + s[2] - CHAMFER or x + s[2], r)
  rule("horizontal", tops[i])
  dim("distance", {a, b}, s[1], x + s[2] / 2, 0)
  if not first then line(a, b) end
  x = x + s[2]
end
add(total, SEATS[#SEATS][1] / 2 - CHAMFER)
dim("dx", {up[#up - 1], up[#up]}, CHAMFER, total + 12, 22)
dim("dy", {up[#up], up[#up - 1]}, CHAMFER, total + 12, 10)
line(up[1], down[1])
line(up[#up], down[#down])
line(up[2], down[2])
line(up[#up - 1], down[#down - 1])

-- The seats' lengths, from shoulder to shoulder and end to end. The
-- profile has a point for the end, two for the first seat, then two a
-- seat, each on a shoulder.
local at, from = 0, down[1]
for i, s in ipairs(SEATS) do
  local to = i == #SEATS and down[#down] or down[2 * i + 1]
  dim("dx", {from, to}, s[2], at + s[2] / 2, -32)
  at, from = at + s[2], to
end
make{type = "dx", refs = {down[1], down[#down]},
     props = {constraint = false, leader = {total / 2, -42}}}
-- The axis, past both ends.
local s, e = point(-8, 0), point(total + 8, 0)
line(s, e, dashed)
rule("coincident", s, axis)
rule("coincident", e, axis)
dim("dx", {s, up[1]}, 8, -4, 34)
dim("dx", {up[#up], e}, 8, total + 4, 34)

-- The keyway, in the middle seat.
local start = SEATS[1][2] + SEATS[2][2]
local k1 = start + (SEATS[3][2] - KEY.length) / 2 + KEY.width / 2
local k2 = k1 + KEY.length - KEY.width
local r = KEY.width / 2
local P, Q = point(k1, 0), point(k2, 0)
rule("coincident", P, axis)
rule("coincident", Q, axis)
dim("dx", {P, Q}, k2 - k1, (k1 + k2) / 2, 38)
dim("dx", {up[5], P}, k1 - start, (start + k1) / 2, 30)
local a1, a2 = point(k1, r), point(k1, -r)
local b1, b2 = point(k2, -r), point(k2, r)
local left = make{type = "arc", refs = {a1, a2}, params = {k1, 0}}
local right = make{type = "arc", refs = {b1, b2}, params = {k2, 0}}
rule("coincident", {feature = left, vertex = "center"}, P)
rule("coincident", {feature = right, vertex = "center"}, Q)
local under, over = line(a2, b1), line(b2, a1)
rule("horizontal", under) -- so both ends are as wide
for _, l in ipairs{under, over} do
  rule("tangent", l, left)
  rule("tangent", l, right)
end
dim("length", {right}, r, k2 + 14, 30)
