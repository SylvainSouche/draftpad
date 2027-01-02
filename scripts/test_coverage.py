#!/usr/bin/env python3
"""How much of the code the tests run, file by file.

    python3 scripts/test_coverage.py [--dir DIR] [--floor PERCENT]

Builds a copy of the sources in DIR (build/coverage), instrumented by
clang, runs every test there (the unit tests, the window's and the Python
client's), and prints the lines covered of each source file. The build in
build/<os>-<arch> is not touched. Fails when a framework is under the floor,
85 percent of its lines. `bmake coverage` runs this.

Needs clang and the llvm-profdata and llvm-cov of its version.
"""

import argparse
import collections
import json
import os
import shutil
import subprocess
import sys

from built_apart import FRAMEWORKS, ROOT, build, run_tests

# Optimized, for Eigen: the solver is many times slower without. What
# lines run is recorded before that, and stays right.
FLAGS = "-O1 -fprofile-instr-generate -fcoverage-mapping"


def tool(name):
    """The LLVM tool that comes with the compiler: another version does
    not read its profiles."""
    compiler = os.environ.get("CXX", "clang++").split()[0]
    path = subprocess.run([compiler, "--print-prog-name=" + name],
                          capture_output=True, text=True,
                          check=True).stdout.strip()
    if not shutil.which(path):
        sys.exit(f"{name} is needed, of the version of {compiler}")
    return [path]


def programs(to):
    """The instrumented binaries, the libraries first."""
    found = []
    for folder, dirs, files in os.walk(to):
        dirs[:] = [d for d in dirs if d not in ("inst", "obj", "runs")]
        for file in files:
            path = os.path.join(folder, file)
            library = file.startswith("libdp") and ".a" not in file
            program = folder.endswith(("/bin", "/tests"))
            if (library or program) and not os.path.islink(path) and \
                    os.access(path, os.X_OK):
                found.append(path)
    return sorted(set(found))


# @impl 0f87-6b30-e7c2-c7cd
def measure(to, profiles):
    """The (covered, total) lines of each source file."""
    raw = [os.path.join(profiles, f) for f in os.listdir(profiles)]
    merged = os.path.join(to, "all.profdata")
    subprocess.run(tool("llvm-profdata") + ["merge", "-sparse", "-o", merged]
                   + raw, check=True)
    lines = {}
    for program in programs(to):
        report = subprocess.run(
            tool("llvm-cov") + ["export", "-summary-only", program,
                                "-instr-profile", merged],
            capture_output=True, text=True)
        if report.returncode != 0:
            continue  # a script, or a program without coverage
        for file in json.loads(report.stdout)["data"][0]["files"]:
            name = os.path.relpath(file["filename"], os.path.realpath(to))
            s = file["summary"]["lines"]
            if s["covered"] >= lines.get(name, (-1, 0))[0]:
                lines[name] = (s["covered"], s["count"])
    return {n: c for n, c in lines.items()
            if n.startswith(FRAMEWORKS) and "/build/" not in n
            and "/tests/" not in n and "SelfTest" not in n}


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--dir",
                        default=os.path.join(ROOT, "build", "coverage"))
    parser.add_argument("--floor", type=float, default=85)
    args = parser.parse_args()
    to = os.path.realpath(os.path.abspath(args.dir))
    profiles = os.path.join(to, "profiles")
    shutil.rmtree(profiles, ignore_errors=True)
    os.makedirs(profiles)
    env = dict(os.environ, QT_QPA_PLATFORM="offscreen",
               CXXFLAGS=FLAGS, LDFLAGS=FLAGS,
               LLVM_PROFILE_FILE=os.path.join(profiles, "%m-%p.profraw"))
    build(to, env)
    failed = run_tests(to, env)
    lines = measure(to, profiles)
    sums = collections.defaultdict(lambda: [0, 0])
    for name in sorted(lines, key=lambda n: lines[n][0] / (lines[n][1] or 1)):
        covered, total = lines[name]
        print(f"{100 * covered / (total or 1):6.1f}%  {covered:5}/{total:<5}"
              f"  {name}")
        for key in (name.split("/")[0], "all"):
            sums[key][0] += covered
            sums[key][1] += total
    print()
    low = []
    for key, (covered, total) in sums.items():
        percent = 100 * covered / total
        print(f"{percent:6.1f}%  {covered:5}/{total:<5}  {key}")
        if percent < args.floor:
            low.append(key)
    if failed:
        sys.exit("tests failed: " + ", ".join(failed))
    if low:
        sys.exit(f"under {args.floor:g}%: " + ", ".join(low))


if __name__ == "__main__":
    main()
