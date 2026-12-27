#!/usr/bin/env python3
"""Checks the rules of CONTRIBUTING.md that a program can check.

    scripts/check_style.py [FILE...]

Lines of 80 columns, no tab, no trailing blank, a comment on what each
C++ file is, no long function, no Qt in the core, no way around the
command API in the GUI. Exits with 1 if a rule is broken.
"""
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
COLUMNS = 80
# The longest body of a function. A topic of the self test, a scenario
# read from top to bottom, may be longer.
LINES, SCENARIO_LINES = 100, 260

# Written elsewhere, kept as they came.
VENDORED = {f"scripts/{n}.py" for n in (
    "build_view", "check_impl", "coverage", "migrate", "model",
    "reconcile", "schema", "trace")}
# Written by a program, or data in the clothes of code.
DATA = {"Gui/draftpad.m/src/TablerIcons.cpp"}
SKIPPED = ("project-model/", "External/", "Model/symbols/")
SOURCES = {".cpp", ".h", ".py", ".lua", ".md", ".mk"}

# Functions that are a table, by file.
TABLES = {("Gui/draftpad.m/src/Icons.cpp", "drawings"),
          ("Model/libdpmodel.m/src/DefaultSymbols.cpp", "defaultSymbolSources")}

# What the GUI may not call on a session: it acts through commands. The
# tests may, and Core, which is the way through.
AROUND = re.compile(r"session\(\)\s*\.\s*(?!execute|lease|version|connect)"
                    r"\w+")
AROUND_FREE = re.compile(r"(Core|SelfTest\w*|Screenshots|GuiCommands)\.cpp$")


def files():
    """The files of the project, new ones too, that the rules are for."""
    out = subprocess.run(
        ["git", "ls-files", "-co", "--exclude-standard"], cwd=ROOT,
        capture_output=True, text=True, check=True).stdout.split("\n")
    return [f for f in out
            if f and (ROOT / f).is_file() and not f.startswith(SKIPPED)
            and f not in VENDORED
            and (Path(f).suffix in SOURCES or Path(f).name == "makefile")]


def lines_of(name, lines):
    """Too long, tabs, blanks at the end."""
    fenced = False
    for i, line in enumerate(lines, 1):
        if line.startswith("```"):
            fenced = not fenced
        # A table's row, a link or a message of the protocol cannot be
        # folded.
        table = name.endswith(".md") and (
            line.startswith("|") or "](http" in line
            or fenced and line.startswith('{"jsonrpc"'))
        if len(line) > COLUMNS and not table and name not in DATA:
            yield i, f"{len(line)} columns"
        if line != line.rstrip():
            yield i, "blank at the end of the line"
        if "\t" in line and not name.endswith(("makefile", ".mk")):
            yield i, "tab"


def ending_of(lines):
    """One newline ends a file."""
    if lines[-1] or len(lines) > 1 and not lines[-2]:
        yield len(lines), "not one newline at the end"


def functions_of(name, lines):
    """Functions with too long a body: { and } alone, at the margin."""
    most = SCENARIO_LINES if re.search(r"SelfTest|Screenshots|tests/",
                                       name) else LINES
    start = None
    for i, line in enumerate(lines, 1):
        if line == "{":
            start = i
        elif line == "}" and start:
            head = re.search(r"(\w+)\(", lines[start - 2])
            table = head and (name, head[1]) in TABLES
            if i - start - 1 > most and not table:
                yield start, f"function of {i - start - 1} lines"
            start = None


def types_of(lines):
    """Types of a header with no comment on what they are."""
    for i, line in enumerate(lines):
        if re.match(r"(class|struct|enum class) (DP_API )?\w+.*\{", line):
            above = i - 1
            while lines[above].startswith(("// @impl", "template")):
                above -= 1
            if not lines[above].startswith("//"):
                yield i + 1, "no comment on what the type is"


def cpp_of(name, lines):
    """What only C++ files are to have."""
    first = next((x for x in lines if x.strip()), "")
    if not first.startswith("//"):
        yield 1, "no comment on what the file is"
    yield from functions_of(name, lines)
    if name.endswith(".h"):
        yield from types_of(lines)
    core = name.startswith(("Model/", "Plugins/"))
    gui = name.startswith("Gui/")
    for i, line in enumerate(lines, 1):
        if core and re.match(r"#include <Q[A-Z]", line):
            yield i, "Qt in the core"
        if gui and not AROUND_FREE.search(name) and AROUND.search(line):
            yield i, "goes around the command API"


# @impl 0f87-6b30-e7c2-2b31
def check(name):
    lines = (ROOT / name).read_text(encoding="utf-8").split("\n")
    yield from lines_of(name, lines)
    yield from ending_of(lines)
    if name.endswith((".cpp", ".h")) and name not in DATA:
        yield from cpp_of(name, lines)


def main():
    asked = [str(Path(a).resolve().relative_to(ROOT)) for a in sys.argv[1:]]
    names = asked or files()
    broken = 0
    for name in names:
        for line, what in check(name):
            print(f"{name}:{line}: {what}")
            broken += 1
    print(f"{len(names)} files, {broken} broken rules")
    return 1 if broken else 0


if __name__ == "__main__":
    sys.exit(main())
