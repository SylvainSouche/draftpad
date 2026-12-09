# draftpad

A simple, free 2D parametric drafting application. The specification
lives in `project-model/` (discovery-driven-dev); code links to it with
`@impl` markers (`python3 scripts/check_impl.py --src Model`).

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
bmake test       # run the unit tests
QT_QPA_PLATFORM=offscreen build/macos-arm64/bin/draftpad --selftest
```

Build without `-j`: a clean parallel build fails in bmake-it.

On FreeBSD (tested on 15.1, amd64): `pkg install qt6-base eigen
nlohmann-json atf lua54`; OpenSSL and Kyua are in the base system. The
`lua54` package is built as C, so build Lua 5.4 as C++ into a prefix
of your own, as a library `liblua5.4-c++` with a `lua5.4-c++.pc`, and
put its pkgconfig directory in `PKG_CONFIG_PATH`. The build goes to
`build/freebsd-amd64`.

## Run

```sh
build/macos-arm64/bin/draftpad [FILE]
```

The GUI. A click on Point, Line or Circle runs the command once, a
double click keeps it on until Escape; shift snaps to the grid and, for
a line, to multiples of 45 degrees. The wheel zooms; the middle button,
or space with the left one, pans; Alt+Left and Alt+Right undo and redo
view changes.

The Constraints and Annotations toolbars and menus hold the tools the
plugins describe (`tools.list`). Click what a tool takes (points,
lines, circles), then, for a dimension, where its leader goes.
Constraints are green, orange once what they hold is fully constrained,
deep red when over-constrained; annotations are gray. The Constraint
check box, in the parameter editor or the right-click menu, turns a
dimension into an annotation and back. While a leader is placed, the
dimension follows the mouse; shift snaps it.

Select (the arrow, on by default) selects and drags: drag a point, a
line or a guide to move it, and what is attached follows, as far as
the constraints let it. Dragging a selected feature moves the whole
selection; a drag is one step of Undo.

Drag from the top ruler to drop a horizontal guide, from the left one
for a vertical guide (shift snaps it). The red axes in the lower-left
corner stand for the x and y axes: a tool that takes a line, such as
Angle, takes one there. Origin and the X and Y axes are selectable
there, on the origin reference and at the top of the tree, and
commands take them as points and lines.

Constraints are green; the constraints linked together turn orange,
in the view and in the tree, once what they link has no degree of
freedom left; deep red when over-constrained.

```sh
build/macos-arm64/bin/dpserver [FILE]
```

It reads JSON-RPC 2.0 messages on stdin, one per line, and answers on
stdout. Each command is a method (`feature.create`, `edit.undo`, ...);
it is also an MCP server (`initialize`, `tools/list`, `tools/call`).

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

### Lua

`script.run {"code": "..."}` runs a sandboxed Lua 5.4 script as one
undoable change (`script.query` only reads); commands are functions:

```lua
local r = dp.geometry.polyline{start = {0, 0}, close = true,
  elements = {{to = {20, 0}}, {to = {20, 20}}, {to = {0, 20}}}}
dp.document.save{path = "square.json"}
```

`dpserver --run SCRIPT.lua [FILE]` runs one headless. `macro.start` and
`macro.stop` record a client's changes as such a script.

### Network

Off by default. With an address chosen explicitly, a certificate and a
token file closed to other users, it also serves clients over TLS:

```sh
dpserver --no-stdio --tcp 127.0.0.1:7820 --tls-cert cert.pem \
         --tls-key key.pem --token-file ~/.draftpad-token
```

A network client's first message is
`{"method":"session.authenticate","params":{"token":"..."}}`; anything
else, or a wrong token, ends the connection. Browsers' requests (HTTP)
are refused.

### Python

`Clients/python/draftpad` is a client with no dependency beyond the
standard library:

```python
from draftpad import Client
with Client.start("build/macos-arm64/bin/dpserver") as dp:  # or Client.connect()
    dp.feature.create(type="point", name="A", params=[0, 0])
    print(dp.feature.list())
# over the network: Client.connect_tls(host, port, token, cafile=...)
```

```sh
python3 Clients/python/test_client.py build/macos-arm64/bin/dpserver
```
