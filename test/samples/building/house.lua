-- Building: an L-shaped house, in millimeters, a floor a layer. The upper
-- floor stands on the corners of the ground floor: a dimension changed
-- below moves the walls above. The upper floor is hidden at first: show
-- its layer to see it over the ground floor.
local WIDTH, DEPTH = 11000, 9000 -- outer axes
local WING, NOTCH = 6000, 4000 -- the leg of the L, and what it leaves out
local WALL, PARTITION = 300, 100

local function make(t) return dp.feature.create(t).id end
local function point(x, y)
  return make{type = "point", anonymous = true, params = {x, y}}
end
local function line(a, b) return make{type = "line", refs = {a, b}} end
local function rule(type, ...) return make{type = type, refs = {...}} end
local function length(l, value, x, y)
  return make{type = "length", refs = {l},
              props = {value = value, leader = {x, y}}}
end
local function gap(a, b, value, x, y)
  return make{type = "distance", refs = {a, b},
              props = {value = value, leader = {x, y}}}
end
local function text(s, x, y)
  return make{type = "text", props = {text = s, position = {x, y}}}
end
local function walls(width, ...)
  dp.geometry.wall{ids = {...}, width = width}
end
local function jamb(opening, side)
  for _, f in ipairs(dp.feature.list{type = "jamb"}) do
    if f.refs[1] == opening and f.props.side == side then return f.id end
  end
end
-- An opening whose near side is held at a distance from an end of its line.
local function opening(kind, l, from, away, width, x, y, swing)
  local o = dp.geometry.opening{wall = l, kind = kind, width = width,
                                at = {x, y}, swing = swing}
  local first = dp.feature.get{id = l}.refs[1] == from
  gap(from, jamb(o.id, first and "start" or "end"), away, x, y)
end

-- The ground floor. Its six corners, counterclockwise.
dp.layer.rename{layer = "Default", name = "Ground floor"}
local top = DEPTH - NOTCH
local A, B, C = point(0, 0), point(WIDTH, 0), point(WIDTH, top)
local D, E, F = point(WING, top), point(WING, DEPTH), point(0, DEPTH)
local ab, bc, cd = line(A, B), line(B, C), line(C, D)
local de, ef, fa = line(D, E), line(E, F), line(F, A)
rule("coincident", A, {frame = "origin"})
for _, l in ipairs{ab, cd, ef} do rule("horizontal", l) end
for _, l in ipairs{bc, de, fa} do rule("vertical", l) end
length(ab, WIDTH, WIDTH / 2, -1200)
length(fa, DEPTH, -1200, DEPTH / 2)
length(ef, WING, WING / 2, DEPTH + 1000)
length(de, NOTCH, WING + 1100, DEPTH - 1500)
-- The kitchen is behind a partition in line with the inner corner.
local K = point(0, top)
local kitchen = line(K, D)
rule("coincident", K, fa)
rule("horizontal", kitchen)
walls(WALL, ab, bc, cd, de, ef, fa)
walls(PARTITION, kitchen)
opening("door", ab, A, 5000, 1000, 5500, 0, "left")
opening("opening", kitchen, K, 2200, 1600, 3000, top)
opening("window", ab, A, 1200, 2400, 2400, 0)
opening("window", ab, B, 1200, 2400, WIDTH - 2400, 0)
opening("window", bc, B, 1500, 2000, WIDTH, 2500)
opening("window", cd, C, 1200, 2600, WIDTH - 2500, top)
opening("window", ef, F, 2000, 2000, 3000, DEPTH)
opening("window", fa, F, 1200, 1500, 0, DEPTH - 1950)
text("Living room", 4200, 2600)
text("Kitchen", 2400, 7000)

-- The upper floor, on the leg of the L only.
dp.layer.create{name = "Upper floor"}
local up1, up2 = line(A, {on = ab, at = {WING, 0}}), nil
local G = dp.feature.get{id = up1}.refs[2]
up2 = line(G, D)
local up3, up4, up5 = line(D, E), line(E, F), line(F, A)
rule("vertical", up2)
walls(WALL, up1, up2, up3, up4, up5)
-- Two bedrooms and a landing.
local M, N = point(0, 3500), point(WING, 3500)
local P, Q = point(0, 5200), point(WING, 5200)
local south, north = line(M, N), line(P, Q)
rule("coincident", M, up5)
rule("coincident", N, up2)
rule("coincident", P, up5)
rule("coincident", Q, up3)
rule("horizontal", south)
rule("horizontal", north)
gap(A, south, 3500, 1000, 1700)
gap(south, north, 1700, 1000, 4350)
walls(PARTITION, south, north)
opening("door", south, N, 700, 800, WING - 1100, 3500, "right")
opening("door", north, Q, 700, 800, WING - 1100, 5200, "left")
opening("window", up1, A, 2000, 2000, 3000, 0)
opening("window", up4, F, 2000, 2000, 3000, DEPTH)
opening("window", up5, A, 3900, 900, 0, 4350)
text("Bedroom 1", 2500, 1800)
text("Landing", 2500, 4300)
text("Bedroom 2", 2500, 7200)
dp.layer.setCurrent{layer = "Ground floor"}
dp.layer.setVisible{layer = "Upper floor", visible = false}
