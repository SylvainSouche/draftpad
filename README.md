# draftpad

A simple, free 2D parametric drafting application. The specification
lives in `project-model/` (discovery-driven-dev); code links to it with
`@impl` markers (`python3 scripts/check_impl.py --src .`).

## Layout

| Framework  | Holds |
|------------|-------|
| `External` | third-party: Eigen, nlohmann/json, Lua, OpenSSL |
| `Model`    | `libdpmodel`, the core (no Qt): document, solver, undo, JSON files, commands, plugin loader, JSON-RPC/MCP server; `dpserver`, the headless server |
| `Plugins`  | `libdpp_basic`: point, line, circle, arc, guide, text, constraints and dimensions |
| `Gui`      | `draftpad`, the Qt 6 GUI: runs the core in-process, every action a command of its API |
| `Clients`  | `python/draftpad`, the Python client |

## Build and test

Needs [bmake-it](https://github.com/SylvainSouche/bmake-it), a C++20
compiler, Eigen, nlohmann/json, Lua 5.4 (built as C++), OpenSSL 3, Qt 6
(Widgets) and ATF/Kyua for the tests.

```sh
bmake            # build everything
bmake test       # check the style, run every test
bmake style      # check the style only
bmake sanitize   # every test, watched for misuse of memory
bmake coverage   # every test, and the lines they run
```

The build goes to `build/<os>-<arch>` (`macos-arm64`, `freebsd-amd64`);
the examples below use the macOS one. `bmake -j4` builds faster.

`bmake test` includes the self test, which drives the window as a user
would, without a screen. To see its checks, one PASS or FAIL each:
`QT_QPA_PLATFORM=offscreen build/macos-arm64/bin/draftpad --selftest`.
With a drawing after it, it times one change to that drawing instead.
`.github/workflows/tests.yml` runs the tests on each push, on Linux, macOS
and FreeBSD.

[CONTRIBUTING.md](CONTRIBUTING.md) has the rules of the code: layers,
commands, comments, tests. `bmake sanitize` and `bmake coverage` build a
copy apart, in `build/sanitize` and `build/coverage`.

`(cd Plugins/libdpp_basic.m && bmake scale)` measures how the constraint
solver scales: time and peak memory for chains of 10 to 4000 constraints
and for buildings of 1, 5 and 20 floors of 20 flats, solved already, after
one dimension changes, and with every point off its place. `bmake scale
SCALE_ARGS="--sizes 10 100 --floors 1"` runs some sizes only. A size over
the limits (300 s and 4000 MB, --seconds and --memory) is estimated from
the growth measured. `bmake test` runs them all too.

`test/samples` holds sample drawings, to open or to start from:

| Sample | What it draws |
|--------|---------------|
| `building/house` | a basement and two floors, with kitchen, five bedrooms, bathrooms and toilets; walls, fixtures, electricity, water, drainage and heating of each |
| `building/flat` | three bedrooms, living room, kitchen, bathroom, toilet and balcony; walls, fixtures, electricity, water, drainage and ventilation |
| `building/stair` | a concrete flight in section, its bars, treads and railing; the plan below |
| `mechanical/flange` | two pipe flanges with gasket and bolts: front view and section |
| `mechanical/connecting_rod` | a rod with split big end, shells, bush and bolts: front view and section |
| `mechanical/bracket` | a bearing bracket in three views, the side one in section |
| `mechanical/stepped_shaft` | a shaft with its gear, bearings and keys in section; sections through the keyways |
| `civil/retaining_wall` | section with bars, drain and ground; elevation of a panel |
| `civil/truss_bridge` | a Pratt truss on piers and piles: elevation, plan and cross-section |
| `civil/road_junction` | kerbs, markings, crossings, drains, water, lighting and trees; cross-section |

Their parts, or trades, are on layers: show and hide them in Layers.
Each is a drawing (`.json`) and the Lua script that makes it, its sizes at
the top: File > Open the one, or Macro > Run Macro the other in a new
drawing. All are fully constrained: change a dimension and the rest
follows. `bmake test` checks that, for every dimension. After changing a
script, `python3 scripts/make_samples.py build/macos-arm64/bin/dpserver`
makes the drawings again.

![The ground floor of the sample house: walls, fixtures, electricity,
water and drainage](docs/images/house.png)

![The sample flange: front view and section](docs/images/flange.png)

![The sample truss bridge: elevation, plan and
cross-section](docs/images/truss_bridge.png)

A script that makes thousands of features, as `house` does, gives
`solve = false` to feature.create and feature.set: the drawing is then
solved once, at its end, or when a command that solves is run.

On FreeBSD (tested on 15.1, amd64): `pkg install qt6-base eigen
nlohmann-json atf lua54`; OpenSSL and Kyua are in the base system. The
`lua54` package is built as C: `sh scripts/build_lua.sh PREFIX` builds
Lua 5.4 as C++ into a prefix of your own; then put `PREFIX/lib/pkgconfig`
in `PKG_CONFIG_PATH`. Homebrew needs the same; MacPorts and Debian have it.

On Debian and Ubuntu, set `CXXFLAGS=-O2` and `JSON_PREFIX=/usr` in the
environment of bmake: its rules for Linux do not optimize, and the package
of nlohmann/json does not say where its headers are.

## The GUI

```sh
build/macos-arm64/bin/draftpad [FILE]
```

![The draftpad window: a plate with a hole, fully constrained, and a
bracket that is not yet](docs/images/window.png)

The left pane holds the feature tree, an icon per type, and below it
the parameter editor of the selected feature; the status bar shows
what is under the mouse, what the command waits for, the mouse
position, the scale and the units.

File > Open Recent lists the last 5 drawings opened or saved, newest
first; one whose file is gone leaves the list when chosen. File > Print
prints the active tab's drawing fitted to the page, black on white
unless the print styles say otherwise, without the grid, guides or
selection: its dialog shows the page, landscape or portrait (as suits
the drawing), then the system's print dialog chooses printer and paper.
File > Export PDF writes it on one page of a standard paper size,
landscape or portrait, at a drawing scale: the largest at which it fits
is offered, and the dialog says whether the drawing fits and shows the
page, its margins and the drawing on it as the PDF will have it. Both
ask whether constraints are printed, as annotations, or only the
annotations; the choice is remembered.

### Drawing

A click on Point, Line or Circle runs the command once, a double click
keeps it on until Escape. A click snaps to a point, a vertex, a
crossing or a curve under the mouse. Shift snaps to the grid; from
the previous point of a line or a polyline, to whichever is nearest
the mouse of a grid point and a multiple of 45 degrees (at a rounded
length or on a grid line), and on a curve to where that direction
meets it. A polyline is clicked point by point; a double click on the
last point, a right click or Enter ends it at the last point made,
a click on its first point closes it. The wheel zooms. The middle button
pans; while it is held, the left one held down zooms (drag down to zoom
in, up to zoom out) and released pans again; releasing the middle one
ends it. With space held the two swap: the left button pans and the
middle one zooms. F reframes, Shift+F zooms on the selection; Alt+Left
and Alt+Right undo and redo view changes.

### Walls

Wall, in the Operations toolbar and the Geometry menu, turns lines into
walls. It asks for a width (`20 cm`; without a unit, in the drawing's)
and a position: centered on the line, or all on its left or on its
right, going from its start to its end. With lines selected, they become
walls at once; otherwise, click them one by one until Escape.

The line stays, drawn as construction geometry, with the two faces of
the wall on either side. It is not flagged as construction, though: it
goes on following its constraints, and the wall follows it. Walls of
one layer that meet at their ends, at a T or by crossing are joined, and
filled as one; those of another layer, such as another floor, are not.
Faces and their corners are snapped to, constrained and measured as any
line: a distance between two faces is the inside of a room, and as a
constraint it moves the walls.

A click on a wall selects it; its width and its position are in the
parameter editor, and Wall on the walls selected changes them all. Split,
Cut and Relimit on a wall give walls. Deleting a wall leaves its line.
Printed, walls are without their lines. Only straight lines become
walls, not arcs.

### Openings, doors and windows

Opening, Door and Window, next to Wall, ask for a width, then put one in
each wall clicked, until Escape; it is shown under the mouse first, red
where there is no room. A door opens on the side of the wall the mouse
is on; shift hinges it at its other side.

An opening is a layer over a split of its wall: the wall is in two
stretches there, each with its own faces, and closes again when the
opening is deleted. The sides of an opening are lines to snap to,
measure from and constrain: a distance constraint from a corner to a
side places the door. Otherwise it keeps its distance to the end of the
wall it is the nearest to; drag it to slide it along. Moved, turned or
made thicker, the wall takes its openings with it; cut, each stays on
its part.

The parameter editor has its width, its position and the end that is
measured from, its kind (a door can become a window), and a door's hinge
and swing, also in its context menu. One that no longer fits its wall, or
meets another, is red and says why.

### Constraints and annotations

Macro > Start Recording records what you change, not what you look at,
until Stop Recording saves it as a Lua file; the status bar says so
meanwhile. What you undo is left out. Run Macro and Run Recent replay a
file on the current drawing, as one undo step; one that fails changes
nothing. A macro repeats the values recorded, and works on another
drawing as far as what it uses was made by itself or is named there.

The Constraints and Annotations toolbars and menus hold the tools the
plugins describe (`tools.list`). Click what a tool takes (points,
lines, circles), then, for a dimension, where its leader goes: until
then the dimension follows the mouse, and shift snaps its leader.
Collinear puts two lines on one line; when they share an end point,
as two segments of a polyline do, it is enough that they are parallel.
Distance takes points and lines. Between two lines it is the gap, and
the constraint keeps them parallel; lines that cross, extended if need
be, are at distance 0, until the constraint is given another value.

![A distance being placed: its leader follows the mouse](docs/images/leader.png)

Constraints are green. The constraints linked together turn orange, in
the view and in the tree, once what they link has no degree of freedom
left, and deep red when they cannot all hold. Annotations are gray.
The Constraint check box, in the parameter editor or the right-click
menu, turns a dimension into an annotation and back. An annotation shows
what it measures, which is not edited; made a constraint, it starts from
that. A constraint's value is typed in the parameter editor; one that
the other constraints do not allow is refused, and the status bar names
those in the way.

### Selecting and dragging

Select, the arrow on its own toolbar, is on by default, and again when
another command ends. A click selects, shift or control adds to the
selection; the tree selects too. Drag a point, a line or a guide to
move it: what is attached follows, as far as the constraints let it.
Dragging a selected feature moves the whole selection; a drag is one
step of Undo.

![Line2 selected: purple in the view and the tree, its fields in the
parameter editor](docs/images/select.png)

### Attributes and graphics

Besides its type's own settings, any feature can carry attributes of
your own: Add... in the Attributes part of the parameter editor asks for
a name, a type (integer, real number, length, angle, yes/no or text)
and a value, typed as for a parameter ("12", "1.5 in", "30°", "yes").
Names and values are edited in place; Remove, or the right-click menu,
deletes the current one, and the menu changes its type. In the tree, a
feature with attributes opens to list them as name: value. Copy and
paste, duplicate and split take them along.

Geometry and guides have their own graphics in the Graphics part: a
color, a line pattern (solid, dash, dot, dash-dot, dash-dot-dot) and
width, and for a point its symbol (cross, plus, small or big dot,
circle, square) and size; Default goes back to the usual look. With
several features selected, the editor shows only their graphics and
sets them on all.

View > Styles edits that usual look, for each kind of entity: points,
lines, circles, arcs, walls (their fill too), doors, windows,
construction geometry, guides, annotations and constraints (with the
colors of the fully and the over-constrained ones). Its Screen tab is
for the view, in pixels, its Print tab for printing and PDF, in
millimeters: color, line pattern and width, a point's symbol and size,
the font and the height of the text of notes and of points' names. The
view follows while the dialog is open; Cancel puts everything back,
Restore Defaults gives the tab shown its built-in look. A feature's own
graphics win over these styles. They are the user's settings, not part
of the drawing.

![Pipe selected: its graphics and attributes in the parameter editor,
listed under it in the tree](docs/images/attributes.png)

### Symbols

A point can be drawn as an SVG symbol: symbol... in its point list
opens the symbol chooser, by library and category, with a search. A
point can also carry a marker annotation: check annotation in its
graphics, choose the symbol, and give its offset from the point (x to
the right, y up) and its size, both in screen pixels or in drawing
units, and whether a leader line goes from the point to it. Symbols are
drawn in the feature's color.

The default library holds common 2D CAD symbols: electrical (outlets,
switches, lights, boards, protection), plumbing and drainage (valves,
pumps, meters, drains, fixtures), HVAC (diffusers, grilles, dampers,
fans, coils, units) and general ones (north arrow, levels, grid
bubbles, section marks). Add library... in the chooser adds a folder of
your own: its SVG files are the symbols, its subfolders their
categories; it is added again at the next start. draftpad reads a
plain subset of SVG (paths, lines, polylines, polygons, rectangles,
circles, ellipses, groups and transforms; stroke and fill) and tells
which files it left out and why: gradients, text, images and style
sheets are not read. A drawing keeps a copy of each symbol it uses, so
it opens the same where the library is not, and copy and paste takes
them along. symbol.list, symbol.get, library.list, library.add and
library.remove give scripts the same.

![Points drawn as symbols and with marker annotations](docs/images/markers.png)

### Rulers, guides and the frame

Drag from the top ruler to drop a horizontal guide, from the left one
for a vertical guide; shift snaps it. The red arrows at the origin and
in the lower-left corner are the frame: Origin, a point, and the X and
Y axes, lines. They are selectable there and at the top of the tree,
and a tool takes them as it takes points and lines, so an angle to the
x axis needs no panning to the origin.

![A vertical guide dragged from the left ruler](docs/images/ruler.png)

### Screenshots

The images above are made from a demo drawing, so that they can be made
again when the GUI changes:

```sh
build/macos-arm64/bin/dpserver --run docs/demo/plate.lua < /dev/null
QT_QPA_PLATFORM=offscreen build/macos-arm64/bin/draftpad \
    --screenshots docs/images docs/demo/plate.json
```

## The server

```sh
build/macos-arm64/bin/dpserver [FILE]
```

It reads JSON-RPC 2.0 messages on stdin, one per line, and answers on
stdout. Each command is a method (`feature.create`, `edit.undo`, ...);
it is also an MCP server, see below.

```json
{"jsonrpc":"2.0","id":1,"method":"feature.create","params":{"type":"point","params":[0,"1 cm"]}}
```

With `--listen` (or `--socket PATH`) it also serves other clients of the
same user on a Unix domain socket, by default
`$TMPDIR/draftpad-<uid>/<pid>.sock`. Each connection is a client with its
own lease: a change takes the free lease on the fly (first class, committed
at once); `lease.request {"class":"servant"}` gives a private branch,
published by `lease.commit`. Clients are notified with `lease.granted`,
`lease.expired` and `drawing.changed`. `--lease-seconds` and
`--lease-extensions` set the lease; `--no-stdio` serves the socket only.

### MCP

An agent sees each command as a tool, `feature_create` for
`feature.create`, with every parameter described; the drawing and the
feature types as resources, `draftpad://drawing` and `draftpad://types`;
and how to work with them as the server's instructions. It speaks on
stdin and stdout, so an MCP client starts one of these:

| Command | The agent works on |
|---------|--------------------|
| `dpserver [FILE]` | a drawing of its own, with no window |
| `dpserver --connect [SOCKET]` | the drawing open in draftpad, seen as it changes; the socket is needed only if several are open |

In a window it also has the commands of the window: `view.get`, `view.image`
(a picture of what the user sees), `view.set`, `view.fit`, `view.zoom`,
`view.undo`, `view.redo`, `view.show`, `view.exportPdf`, `selection.get`,
`selection.set`, `tool.get` and `tool.set`. Reading needs nothing; driving the
window needs a lease of scope `gui` or `both`. They change no drawing.

MCP over HTTP is not there.

### Lua

`script.run {"code": "..."}` runs a sandboxed Lua 5.4 script as one
undoable change (`script.query` only reads, and can write no file); commands
are functions:

```lua
local r = dp.geometry.polyline{start = {0, 0}, close = true,
  elements = {{to = {20, 0}}, {to = {20, 20}}, {to = {0, 20}}}}
dp.document.save{path = "square.json"}
```

`dpserver --run SCRIPT.lua [FILE]` runs one headless. `macro.start` and
`macro.stop` record a client's changes as such a script.

A script ends with `script-limit` after 200 million instructions, 10 seconds
of its own, 10 minutes in the commands it runs, or 256 MB, and cannot catch
that. Its metatables have no `__gc`.

### Files

`document.save` and `view.exportPdf` replace no other file, and no drawing
that changed on disk, unless given `"force": true`. While a client has the
lease, no other writes a file, the user of the window excepted.

### Network

Off by default. With an address chosen explicitly, a certificate and a
token file closed to other users, it also serves clients over TLS:

```sh
dpserver --no-stdio --tcp 127.0.0.1:7820 --tls-cert cert.pem \
         --tls-key key.pem --token-file ~/.draftpad-token
```

A network client's first message is
`{"method":"session.authenticate","params":{"token":"..."}}`; anything
else, or a wrong token, ends the connection. It has 10 seconds and 4 KB to
do so, and 16 clients at most can be that far. Browsers' requests (HTTP)
are refused. No message may nest more than 100 levels deep.

### Python

`Clients/python/draftpad` is a client with no dependency beyond the
standard library:

```python
from draftpad import Client
# or Client.connect()
with Client.start("build/macos-arm64/bin/dpserver") as dp:
    dp.feature.create(type="point", name="A", params=[0, 0])
    print(dp.feature.list())
# over the network: Client.connect_tls(host, port, token, cafile=...)
```

```sh
python3 Clients/python/test_client.py build/macos-arm64/bin/dpserver
```

## License

draftpad is under the [BSD 3-Clause License](LICENSE).

The icons in `Gui/draftpad.m/src/TablerIcons.cpp` are from
[Tabler Icons](https://tabler.io/icons), under the MIT License, whose
notice is in that file. Qt, Eigen, nlohmann/json, Lua and OpenSSL are not
part of this repository; each has its own license.
