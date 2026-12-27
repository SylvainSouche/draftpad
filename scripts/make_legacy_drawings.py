#!/usr/bin/env python3
"""Writes Plugins/libdpp_basic.m/tests/legacy_drawings.h: drawings saved
by earlier builds of draftpad, one per generation of the file format, for
basic_test's legacy_drawings test to open with the current code.

Each generation is built from its own commit and asked, over dpserver's
JSON-RPC on stdin, to make the same drawing as far as it can: points,
lines, a circle, constraints, dimensions, a note, a guide, anonymous
points, decimals and a non-ASCII text; then anchors, tabs and layers,
hidden elements, as they appear. What the old build reports of each
feature (type, name, params, flags) is kept with the file, so the test
checks the current code reads the same drawing.

    python3 scripts/make_legacy_drawings.py NAME=BUILD_ROOT...

BUILD_ROOT is a checkout of that commit, built (Model and Plugins), for
example:

    git worktree add --detach /tmp/gen1 f7a8523
    (cd /tmp/gen1/Model && bmake) && (cd /tmp/gen1/Plugins && bmake)
    python3 scripts/make_legacy_drawings.py f7a8523=/tmp/gen1 ...

The generations of 2026-12: f7a8523 (features only), dadbf05 (anchors),
64e23b1 (tabs and layers), d5f85d6 (hidden elements).
"""
import json
import os
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "Plugins", "libdpp_basic.m", "tests",
                   "legacy_drawings.h")


class Server:
    def __init__(self, root):
        key = "macos-arm64"
        server = os.path.join(root, "Model", "build", key, "bin", "dpserver")
        plugins = os.path.join(root, "Plugins", "build", key, "lib")
        env = dict(os.environ)
        env["DYLD_LIBRARY_PATH"] = os.path.join(root, "Model", "build", key,
                                                "lib")
        env["LC_ALL"] = env["LANG"] = "C"
        self.p = subprocess.Popen(
            [server, "--plugins", plugins, "--no-default-plugins"],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL, env=env, text=True)
        self.n = 0
        self.skipped = []

    def call(self, method, params=None):
        self.n += 1
        req = {"jsonrpc": "2.0", "id": self.n, "method": method,
               "params": params or {}}
        self.p.stdin.write(json.dumps(req) + "\n")
        self.p.stdin.flush()
        r = json.loads(self.p.stdout.readline())
        if "error" in r:
            raise RuntimeError(r["error"].get("message", str(r["error"])))
        return r["result"]

    def maybe(self, what, method, params=None):
        """A step this generation may not have: skipped if it fails."""
        try:
            return self.call(method, params)
        except RuntimeError as e:
            self.skipped.append(f"{what}: {e}")
            return None

    def close(self):
        self.p.stdin.close()
        self.p.wait(timeout=10)


def make(root):
    s = Server(root)
    s.call("document.setUnit", {"unit": "cm"})

    def create(what, **f):
        r = s.maybe(what, "feature.create", f)
        return r["id"] if r else None

    def segment(what, name, a, b):
        """A line between two places: anonymous points, made by the line
        itself where the build can, or else first."""
        made = s.maybe(what, "feature.create",
                       {"type": "line", "name": name, "refs": [a, b]})
        if made:
            return made["id"]
        s.skipped.pop()
        ends = [create(what, type="point", anonymous=True, params=p)
                for p in (a, b)]
        return create(what, type="line", name=name, refs=ends)

    # Geometry, with decimals of every kind.
    create("point", type="point", name="A", params=[0, 0])
    create("point", type="point", name="B", params=[60.125, 0])
    create("point", type="point", name="C", params=[60.125, 40.5])
    create("point", type="point", name="Tiny",
           params=[1.0e-7, -12.345678901234567])
    ab = create("line", type="line", name="AB", refs=["A", "B"])
    bc = create("line", type="line", name="BC", refs=["B", "C"])
    create("construction", type="line", name="AC", refs=["A", "C"],
           construction=True)
    segment("anonymous ends", "Free", [10.25, 50], [30.75, 50])
    create("circle", type="circle", name="Hole", refs=["A"], params=[8.5])
    if not create("arc", type="arc", name="Arc", refs=["C"], params=[5],
                  props={"start": 0, "sweep": 90}):
        s.skipped.pop()
        create("arc", type="arc", name="Arc", refs=["C"],
               params=[5, 0, 90])
    # Constraints and dimensions.
    create("coincident", type="coincident", refs=["A", {"frame": "origin"}])
    create("horizontal", type="horizontal", refs=[ab])
    create("vertical", type="vertical", refs=[bc])
    create("length", type="length", name="Width", refs=[ab],
           props={"value": 60.125, "leader": [30, -10]})
    create("angle", type="angle", refs=[ab, "AC"],
           props={"value": 33.97, "leader": [20, 5]})
    create("distance note", type="distance", refs=["A", "C"],
           props={"value": 72.459, "constraint": False,
                  "leader": [40, 30]})
    # A note, a guide, an inactive line.
    create("text", type="text", name="Note", refs=["Hole"],
           props={"text": "Ø17 — 1.5 mm « percé »", "position": [20, 55]})
    create("guide", type="guide", name="G", params=[80.5],
           props={"orientation": "vertical"})
    off = segment("inactive", "Off", [0, -20], [10, -20])
    if off:
        s.maybe("inactive", "feature.set", {"id": off, "active": False})
    # Anchors: a point kept on a curve.
    create("anchor", type="point", name="OnAB", params=[20, 0],
           anchors=[ab])
    # Tabs and layers.
    tab = s.maybe("tabs", "tab.create", {"name": "Level 1"})
    if tab:
        s.maybe("layers", "layer.create", {"name": "Fluids"})
        segment("on a layer", "Pipe", [0, 100], [50, 100])
        s.maybe("hidden layer", "layer.setVisible",
                {"layer": "Fluids", "visible": False})
        s.maybe("tabs", "tab.activate", {"tab": "Default"})
    # Hidden elements.
    s.maybe("hidden", "feature.hide", {"ids": ["Free"]})

    with tempfile.TemporaryDirectory() as d:
        path = os.path.join(d, "drawing.json")
        s.call("document.save", {"path": path})
        with open(path, encoding="utf-8") as f:
            text = f.read()
    listed = s.call("feature.list")
    s.close()
    features = listed["features"] if isinstance(listed, dict) else listed
    expect = []
    for f in features:
        expect.append({k: f[k] for k in ("id", "type", "name", "params",
                                          "anonymous", "construction",
                                          "active", "hidden")
                       if k in f})
    return text, expect, s.skipped


def main():
    gens = [a.split("=", 1) for a in sys.argv[1:]]
    if not gens:
        sys.exit(__doc__)
    out = ["// Generated by scripts/make_legacy_drawings.py: do not edit.",
           "// Drawings saved by earlier builds, one per generation of the",
           "// file format, and what each build reported of its features.",
           "#pragma once", "", "namespace legacy {", "",
           "/// A drawing as an earlier version saved it.",
           "struct Drawing {",
           "    const char *commit; ///< the build that saved it",
           "    const char *file;   ///< the file, as saved",
           "    const char *expect; ///< its features, as that build saw them",
           "};", "", "inline const Drawing drawings[] = {"]
    for name, root in gens:
        text, expect, skipped = make(root)
        for line in skipped:
            print(f"{name}: skipped {line}", file=sys.stderr)
        for raw in (text, json.dumps(expect, ensure_ascii=False, indent=1)):
            assert ")json\"" not in raw
        out.append(f"    {{\"{name}\",")
        out.append(f"     R\"json({text})json\",")
        out.append("     R\"json(" + json.dumps(expect, ensure_ascii=False,
                                                indent=1) + ")json\"},")
    out += ["};", "", "} // namespace legacy", ""]
    with open(OUT, "w", encoding="utf-8") as f:
        f.write("\n".join(out))
    print(f"wrote {OUT}")


if __name__ == "__main__":
    main()
