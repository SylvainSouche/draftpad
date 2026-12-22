-- Civil engineering: a Pratt truss bridge in elevation, in meters. The
-- panels share the span evenly: the span, the height and the panels'
-- number make the whole of it.
dp.document.setUnit{unit = "m"}
local SPAN, HEIGHT, PANELS = 48, 6.5, 8 -- an even number of panels
local PIER, SEAT = 5, 0.8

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
local function text(s, x, y, on)
  return make{type = "text", refs = on and {on} or nil,
              props = {text = s, position = {x, y}}}
end

local chord = {width = 3}
local p = SPAN / PANELS
local A, B = point(0, 0), point(SPAN, 0)
rule("coincident", A, {frame = "origin"})
local deck = line(A, B, chord)
rule("horizontal", deck)
dim("length", {deck}, SPAN, SPAN / 2, -9)

-- The nodes: the lower ones along the deck, the upper ones over them.
local low, high = {[0] = A, [PANELS] = B}, {}
for i = 1, PANELS - 1 do
  low[i] = point(i * p, 0)
  make{type = "curveParameter", refs = {low[i], deck},
       props = {value = i / PANELS}}
  high[i] = point(i * p, HEIGHT)
end
local upper = line(high[1], high[PANELS - 1], chord)
rule("horizontal", upper)
for i = 1, PANELS - 1 do
  local post = line(low[i], high[i])
  rule("vertical", post)
  if i > 1 and i < PANELS - 1 then rule("coincident", high[i], upper) end
  if i == 1 then dim("length", {post}, HEIGHT, -4, HEIGHT / 2) end
end
local rake = line(A, high[1], chord)
line(high[PANELS - 1], B, chord)
-- The diagonals go down toward the middle: they are in tension.
for i = 1, PANELS - 2 do
  if i < PANELS / 2 then
    line(high[i], low[i + 1])
  else
    line(low[i], high[i + 1])
  end
end
make{type = "distance", refs = {low[1], low[2]},
     props = {constraint = false, leader = {1.5 * p, -3}}}
make{type = "angle", refs = {deck, rake},
     props = {constraint = false, leader = {3.4, 1.4}}}

-- The bearings: a pinned one, and one that rolls.
local L, R = point(-SEAT, -1.4), point(SEAT, -1.4)
rule("symmetric", L, R, {frame = "y-axis"})
line(A, L)
line(A, R)
local plate = line(L, R)
dim("length", {plate}, 2 * SEAT, -4, -2.3)
dim("distance", {A, plate}, 1.4, -4, -0.7)
local C = point(SPAN, -0.7)
rule("vertical", B, C)
local roller = make{type = "circle", refs = {C}, params = {0.7}}
rule("coincident", B, roller)
local M, N = point(SPAN - SEAT, -1.4), point(SPAN + SEAT, -1.4)
local rail = line(M, N)
rule("tangent", rail, roller)
rule("collinear", plate, rail)
dim("dx", {M, C}, SEAT, SPAN - 5, -4.5)
dim("length", {rail}, 2 * SEAT, SPAN + 4, -2.3)

-- The piers, as wide on both sides of the bearings.
for _, side in ipairs{{L, R, -1, 0}, {N, M, 1, SPAN}} do
  local out, inn, s, x = table.unpack(side)
  local a, b = point(x + s * 1.6, -1.4), point(x - s * 1.6, -1.4)
  local c, d = point(x + s * 1.6, -1.4 - PIER), point(x - s * 1.6, -1.4 - PIER)
  local cap = line(a, b)
  local foot = line(c, d)
  local face = line(a, c)
  rule("vertical", face)
  rule("vertical", line(b, d))
  rule("horizontal", cap)
  rule("horizontal", foot)
  dim("dx", s < 0 and {a, out} or {out, a}, 1.6 - SEAT, x + s * 5, -3.4)
  dim("dx", s < 0 and {inn, b} or {b, inn}, 1.6 - SEAT, x - s * 5, -3.4)
  rule("horizontal", a, out)
  dim("length", {face}, PIER, x + s * 5, -1.4 - PIER / 2)
end
text("Pinned", 4.5, -2.2)
text("Rolling", SPAN - 7, -2.2)
