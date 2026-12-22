-- Civil engineering: a cantilever retaining wall in section, in meters:
-- footing with toe, heel and shear key, battered stem, the main bars at
-- their cover, and the ground on both sides.
dp.document.setUnit{unit = "m"}
local HEIGHT, CREST, STEM = 5.0, 0.30, 0.55 -- of the stem: top, bottom
local BASE, THICK, TOE = 3.60, 0.50, 0.90
local KEY, COVER, FILL = 0.40, 0.05, 10 -- the backfill's slope: degrees
local FRONT = 0.60 -- the ground over the toe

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

-- The concrete, counterclockwise from the toe.
local kx = TOE + STEM - KEY
local xy = {{0, 0}, {kx, 0}, {kx, -KEY}, {kx + KEY, -KEY}, {kx + KEY, 0},
            {BASE, 0}, {BASE, THICK}, {TOE + STEM, THICK},
            {TOE + STEM, THICK + HEIGHT},
            {TOE + STEM - CREST, THICK + HEIGHT}, {TOE, THICK},
            {0, THICK}}
local P, side = {}, {}
for i, p in ipairs(xy) do P[i] = point(p[1], p[2]) end
for i = 1, #P do side[i] = line(P[i], P[i % #P + 1]) end
rule("coincident", P[1], {frame = "origin"})
for _, i in ipairs{1, 3, 5, 7, 9, 11} do rule("horizontal", side[i]) end
for _, i in ipairs{2, 4, 6, 8, 12} do rule("vertical", side[i]) end
rule("horizontal", P[1], P[5])
rule("horizontal", P[8], P[11])
rule("vertical", P[4], P[8]) -- the key is under the back of the stem
dim("dx", {P[1], P[6]}, BASE, BASE / 2, -1.6)
dim("dx", {P[1], P[11]}, TOE, TOE / 2, -1.2)
dim("dx", {P[11], P[8]}, STEM, TOE + STEM / 2, -1.2)
dim("length", {side[6]}, THICK, BASE + 0.6, THICK / 2)
dim("length", {side[8]}, HEIGHT, BASE + 0.6, THICK + HEIGHT / 2)
dim("length", {side[9]}, CREST, TOE + STEM - CREST / 2,
    THICK + HEIGHT + 0.5)
dim("length", {side[3]}, KEY, TOE + STEM - KEY / 2, -0.65)
dim("length", {side[4]}, KEY, TOE + STEM + 0.5, -KEY / 2)

-- The bars in tension: down the back of the stem, then the top of the
-- heel.
local bar = {color = "#b03020", width = 2}
local c = COVER
local S1 = point(TOE + STEM - c, THICK + HEIGHT - c)
local S2 = point(TOE + STEM - c, c)
local S3 = point(TOE + c, c)
local stem = line(S1, S2, bar)
local hook = line(S2, S3, bar)
rule("vertical", stem)
rule("horizontal", hook)
make{type = "angle", refs = {side[10], stem}, -- the batter
     props = {constraint = false, leader = {TOE + STEM / 2, 3.2}}}
dim("distance", {S1, side[8]}, c, 2.2, THICK + HEIGHT - 0.3)
dim("distance", {S1, side[9]}, c, 0.6, THICK + HEIGHT)
dim("distance", {S2, side[1]}, c, 0.35, -0.3)
dim("dx", {P[11], S3}, c, TOE - 0.4, 0.3)
local H1, H2 = point(TOE + c, THICK - c), point(BASE - c, THICK - c)
local heel = line(H1, H2, bar)
rule("horizontal", heel)
rule("vertical", H1, S3)
dim("distance", {H2, side[7]}, c, 2.8, THICK + 0.3)
dim("distance", {H2, side[6]}, c, BASE + 0.25, 0.9)

-- The ground.
local soil = {color = "#7a5a30", line = "dash-dot"}
local top = THICK + HEIGHT - 0.15
local far = 5.2
local G1 = point(TOE + STEM, top)
local G2 = point(far, top + (far - TOE - STEM) * math.tan(math.rad(FILL)))
rule("coincident", G1, side[8])
dim("distance", {G1, P[9]}, 0.15, 2.0, THICK + HEIGHT + 0.3)
local fill = line(G1, G2, soil)
dim("angle", {{frame = "x-axis"}, fill}, FILL, 3.4, 5.6)
dim("dx", {P[1], G2}, far, 2.6, -2.0)
local ground = THICK + FRONT
local batter = (STEM - CREST) / HEIGHT
local F1, F2 = point(-1.2, ground), point(TOE + FRONT * batter, ground)
local front = line(F1, F2, soil)
rule("horizontal", front)
rule("coincident", F2, side[10])
dim("dy", {P[12], F1}, FRONT, -1.5, THICK + FRONT / 2)
dim("dx", {F1, P[12]}, 1.2, -0.6, 1.7)
text("Backfill", 2.8, 3.4)
text("Main bars", -0.6, 4.2, stem)
