# draftpad

A simple, free 2D parametric drafting application. The specification
lives in `project-model/` (discovery-driven-dev); code links to it with
`@impl` markers (`python3 scripts/check_impl.py --src Model`).

## Layout

| Framework  | Holds |
|------------|-------|
| `External` | third-party headers: Eigen, nlohmann/json |
| `Model`    | `libdpmodel`, the core (no Qt): document, solver, undo, JSON files, commands, plugin loader, JSON-RPC/MCP server; `dpserver`, the headless server |
| `Plugins`  | `libdpp_basic`: point, line, circle, arc, guide, text, constraints and dimensions |
| `Gui`      | (to come) the Qt 6 GUI |
| `Clients`  | `python/draftpad`, the Python client |

## Build and test

Needs [bmake-it](https://github.com/SylvainSouche/bmake-it), a C++20
compiler, Eigen, nlohmann/json, and ATF/Kyua for the tests.

```sh
bmake            # build everything
bmake test       # run the unit tests
```

## Run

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

### Python

`Clients/python/draftpad` is a client with no dependency beyond the
standard library:

```python
from draftpad import Client
with Client.start("build/macos-arm64/bin/dpserver") as dp:  # or Client.connect()
    dp.feature.create(type="point", name="A", params=[0, 0])
    print(dp.feature.list())
```

```sh
python3 Clients/python/test_client.py build/macos-arm64/bin/dpserver
```
