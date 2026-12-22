-- Building: a flight of stairs in section, in millimeters. Its total
-- rise and run drive it; the nosings share the pitch line evenly, so
-- every riser and every tread stay equal.
local STEPS = 16
local RISE, RUN = 2800, STEPS * 280
local WAIST, RAIL, SLAB = 160, 900, 200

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
-- An annotation: it shows what it measures, and drives nothing.
local function note(type, refs, x, y)
  return make{type = type, refs = refs,
              props = {constraint = false, leader = {x, y}}}
end

local r, g = RISE / STEPS, RUN / STEPS
-- The pitch line, from the floor a tread before the first nosing to the
-- landing.
local Z, L = point(0, 0), point(RUN, RISE)
rule("coincident", Z, {frame = "origin"})
local pitch = line(Z, L, dashed)
dim("dx", {Z, L}, RUN, RUN / 2, -700)
dim("dy", {Z, L}, RISE, -500, RISE / 2)

-- The steps, from the foot of the first riser.
local foot = point(g, 0)
rule("horizontal", Z, foot)
line(Z, foot)
local corner, first, one = foot, nil, nil -- riser, nosing
for i = 1, STEPS do
  local nosing = L
  if i < STEPS then
    nosing = point(i * g, i * r)
    make{type = "curveParameter", refs = {nosing, pitch},
         props = {value = i / STEPS}}
  end
  local riser = line(corner, nosing)
  rule("vertical", riser)
  first, one = first or riser, one or nosing
  if i < STEPS then
    corner = point((i + 1) * g, i * r)
    local tread = line(nosing, corner)
    rule("horizontal", tread)
    if i == 5 then note("length", {tread}, 5.5 * g, 5 * r + 260) end
  end
end
note("length", {first}, 2 * g, 60)
note("angle", {{frame = "x-axis"}, pitch}, 1100, 300)

-- The landing, then the underside, parallel to the pitch and a waist
-- away from the inner corners.
local M, N = point(RUN + 1200, RISE), point(RUN + 1200, RISE - SLAB)
local landing, edge = line(L, M), line(M, N)
rule("horizontal", landing)
rule("vertical", edge)
dim("length", {landing}, 1200, RUN + 600, RISE + 400)
dim("length", {edge}, SLAB, RUN + 1500, RISE - 100)
local len = math.sqrt(RISE * RISE + RUN * RUN)
local drop = (r * RUN + WAIST * len) / RUN -- of the soffit, under the pitch
local slope = RISE / RUN
local S, T = point(drop / slope, 0),
             point((RISE - SLAB + drop) / slope, RISE - SLAB)
local soffit = line(S, T)
line(T, N)
line(foot, S)
rule("horizontal", foot, S)
rule("horizontal", T, N)
rule("parallel", soffit, pitch)
dim("distance", {corner, soffit}, WAIST, RUN + 300, RISE - 900)

-- The handrail, over the first nosing and the last.
local H, K = point(g, r + RAIL), point(RUN, RISE + RAIL)
local rail = line(H, K)
rule("parallel", rail, pitch)
local newel = line(one, H)
rule("vertical", newel)
rule("vertical", line(L, K))
dim("length", {newel}, RAIL, -100, r + RAIL / 2)
