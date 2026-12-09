-- The demo drawing of the documentation's screenshots: a plate with a
-- hole, fully constrained (orange), and a bracket that is not yet
-- (green). Run from the top of the repository:
--   dpserver --run docs/demo/plate.lua
local function make(t) return dp.feature.create(t).id end
local function point(name, x, y)
  return make{type = "point", name = name, params = {x, y}}
end
local function line(a, b) return make{type = "line", refs = {a, b}} end
local function note(type, refs, props)
  return make{type = type, refs = refs, props = props or {}}
end

-- The plate, its corner on the origin.
local A, B = point("A", 0, 0), point("B", 60, 0)
local C, D = point("C", 60, 40), point("D", 0, 40)
local ab, bc, cd, da = line(A, B), line(B, C), line(C, D), line(D, A)
note("coincident", {A, {frame = "origin"}})
note("horizontal", {ab})
note("horizontal", {cd})
note("vertical", {bc})
note("vertical", {da})
note("length", {ab}, {value = 60, leader = {30, -10}})
note("length", {bc}, {value = 40, leader = {72, 20}})

-- The hole.
local E = point("E", 30, 20)
local hole = make{type = "circle", refs = {E}, params = {8}}
note("length", {hole}, {value = 8, leader = {44, 32}})
note("dx", {A, E}, {value = 30, leader = {0, 48}})
note("dy", {A, E}, {value = 20, leader = {-10, 0}})

-- A bracket beside it, only partly constrained.
local F, G, H = point("F", 90, 0), point("G", 120, 6), point("H", 96, 34)
local fg, gh = line(F, G), line(G, H)
note("angle", {fg, gh}, {value = 105, leader = {112, 14}})
note("fixed", {F})

-- A guide, and a note.
make{type = "guide", params = {80}, props = {orientation = "vertical"}}
note("text", {hole}, {text = "Ø16 through", position = {20, 55}})

dp.document.save{path = "docs/demo/plate.json"}
