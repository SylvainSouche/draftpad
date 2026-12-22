-- Mechanical: a pipe flange, in millimeters: the front view, and a
-- section beside it projected from the front, so that a diameter changed
-- on one changes both.
local OUTER, BOLTS, HUB, BORE = 160, 120, 80, 50 -- diameters
local COUNT, HOLE = 8, 14
local PLATE, LENGTH = 18, 45 -- thickness, and total length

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
local function circle(center, d, x, y, style)
  local c = make{type = "circle", refs = {center}, params = {d / 2},
                 style = style}
  make{type = "length", refs = {c},
       props = {value = d, measure = "diameter", leader = {x, y}}}
  return c
end

-- The front view.
local O = point(0, 0)
rule("coincident", O, {frame = "origin"})
local outer = circle(O, OUTER, -80, 80)
local bolts = circle(O, BOLTS, -92, 55, dashed)
local hub = circle(O, HUB, -96, -60)
local bore = circle(O, BORE, -80, -85)
for i = 0, COUNT - 1 do
  local a = (i + 0.5) * 360 / COUNT
  local rad = math.rad(a)
  local P = point(BOLTS / 2 * math.cos(rad), BOLTS / 2 * math.sin(rad))
  make{type = "curveParameter", refs = {P, bolts}, props = {value = a}}
  local h = make{type = "circle", refs = {P}, params = {HOLE / 2}}
  make{type = "length", refs = {h},
       props = {value = HOLE, measure = "diameter",
                leader = {1.5 * BOLTS / 2 * math.cos(rad),
                          1.5 * BOLTS / 2 * math.sin(rad)}}}
end

-- The tops of the circles, that the section takes its heights from.
local function top(c, d)
  local P = point(0, d / 2)
  rule("coincident", P, c)
  rule("vertical", O, P)
  return P
end
local high, mid, low = top(outer, OUTER), top(hub, HUB), top(bore, BORE)

-- The section: its upper half, then its mirror image.
local X = 140
local corners = {{X, low, BORE}, {X, high, OUTER}, {X + PLATE, high, OUTER},
                 {X + PLATE, mid, HUB}, {X + LENGTH, mid, HUB},
                 {X + LENGTH, low, BORE}}
local up, down = {}, {}
local axis = {frame = "x-axis"}
for i, c in ipairs(corners) do
  up[i] = point(c[1], c[3] / 2)
  down[i] = point(c[1], -c[3] / 2)
  make{type = "symmetric", refs = {up[i], down[i], axis}}
  rule("horizontal", c[2], up[i])
end
rule("vertical", up[1], up[2])
rule("vertical", up[3], up[4])
rule("vertical", up[5], up[6])
local sides = {}
for i = 1, #corners do
  local n = i % #corners + 1
  sides[i] = line(up[i], up[n])
  line(down[i], down[n])
end
for _, i in ipairs{1, 6} do line(up[i], down[i]) end
dim("dx", {O, up[1]}, X, X / 2, -105)
dim("dx", {up[2], up[3]}, PLATE, X + PLATE / 2, 95)
dim("dx", {down[1], down[5]}, LENGTH, X + LENGTH / 2, -100)
