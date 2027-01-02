# Writing code for draftpad

What a program can check of these rules, `scripts/check_style.py` checks;
`bmake test` runs it first.

## Layers

| Layer | Is | Never |
|-------|----|-------|
| Model: `Model`, `Plugins` | the drawing, its solver, its commands | includes Qt |
| View: `Viewer`, `NotePainter`, `Overlay`, `ParamPanel`, `DrawingTree`, dialogs | draws, and says what the user did | decides what it means |
| Controller: `ToolController`, `MainWindow`, `GuiCommands` | turns what the user did into commands | draws |

- The GUI acts on the drawing, and asks about it, only through commands
  (`Core::run`). A computation the GUI needs is a command of the core or of
  a plugin, so that a script and an agent have it too.
- The state of the view (what is seen, the tool, the gesture) is in
  `ViewPort` and `ToolState`, not in widgets.
- Another client may set anything the core accepts. The GUI reads a
  property through `Shape::prop` or `Shape::placeProp`, which expect that.

## Commands and MCP

A command is a tool of the MCP server the moment it is registered:

- Its description says what it does, and each parameter has one, made with
  `dp::schema`. The tests refuse a command without.
- Its `Access` says whether it reads, adds, edits, writes a file or only
  moves some state. `script.query` runs those that read, and no other.
- It checks the values it is given and throws `dp::Error` with a code that a
  program can act on. `Session::execute` has already refused unknown or
  missing parameters.
- A feature type declares its properties in `props()`; the core refuses
  what does not fit them, and `types.list` tells them.
- Commands on the window (`view.*`, `selection.*`, `tool.*`) are in
  `GuiCommands`. They change no drawing and are in no undo.

## Files and functions

- A file has one purpose, and starts by saying which: `/// @file` in a
  header, a `//` comment in a `.cpp`.
- A function does one thing. Its body has 100 lines at most, better 40; a
  scenario of a test, read from top to bottom, 260. A table is data, and is
  named in the checker.
- Lines have 80 columns at most, spaces and no tabs, nothing at the end.
  Only a table or a link in Markdown may be longer.
- C++20, four spaces, the brace of a function on its own line. Types are
  `LikeThis`, functions and variables `likeThis`, members `likeThis_`,
  constants `kLikeThis`. What does not change is `const`.
- What only one file uses is in an anonymous namespace there.
- No warnings, with clang on macOS and FreeBSD.

## Comments

- Every type of a header has a `///` comment, and every function whose name
  does not say it all: what it is or does, what it takes, what it throws.
- In a function, a comment says why: a reason, a unit, a case that is easy
  to miss. What the code says itself needs none.
- Plain, complete sentences. No history, no names, no commented-out code.
- `// @impl <id>` ties code to an object of `project-model`; `python3
  scripts/check_impl.py --src .` checks them. New tests carry none.

## Tests

| Test | For |
|------|-----|
| `Model/libdpmodel.m/tests/model_test` | the core with no plugin: undo, leases, files, the protocols |
| `Model/libdpmodel.m/tests/limits_test` | that nothing given to the core stops it: deep input, endless scripts, files written |
| `Plugins/libdpp_basic.m/tests/basic_test` | features, constraints and operations, through commands |
| `Plugins/libdpp_basic.m/tests/api_test` | the API at its edges: wrong arguments, odd values, macros |
| `Plugins/libdpp_basic.m/tests/keep_test` | that no drawing is lost: failed opens and saves, values no file can hold |
| `Plugins/libdpp_basic.m/tests/damage_test` | files and messages damaged from a fixed seed: refused or read, and nothing stops |
| `Plugins/libdpp_basic.m/tests/samples` | the sample drawings |
| `solver_compare`, `solver_scale` | the sparse solver against the dense one, and how it grows |
| `Gui/window.tst` | the window: its self test (`SelfTest*.cpp`), driven as a user would, in two locales; the time of a change to the largest sample; the README's images |
| `Plugins/client.tst` | `Clients/python/test_client.py`: the server from outside: pipes, sockets, TLS, its options |

- A fix comes with a test that failed before it.
- A test goes through commands or through the mouse and keyboard, not
  through what is inside.
- `bmake test` runs them all. So does `bmake sanitize`, with the address and
  undefined behavior sanitizers, and `bmake coverage`, which fails when a
  framework has under 85% of its lines run; both but for `solver_scale`.
