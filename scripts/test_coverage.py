#!/usr/bin/env python3
"""How much of the code the tests run, file by file.

    python3 scripts/test_coverage.py [--dir DIR] [--floor PERCENT]

Builds a copy of the sources in DIR (build/coverage), instrumented by
clang, runs every test there (the unit tests, the GUI's self test and the
Python client's), and prints the lines covered of each source file. The
build in build/<os>-<arch> is not touched. With --floor, fails when a
framework is under that percentage of lines.

Needs clang and the llvm-profdata and llvm-cov of its version.
"""

import argparse
import collections
import concurrent.futures
import json
import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# Optimized, for Eigen: the solver is many times slower without. What
# lines run is recorded before that, and stays right.
FLAGS = "-O1 -fprofile-instr-generate -fcoverage-mapping"
FRAMEWORKS = ("Model", "Plugins", "Gui")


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


def copy_sources(to):
    """Brings the copy in line with the working tree, uncommitted files
    included; what did not change keeps its date, and its objects."""
    names = subprocess.run(
        ["git", "ls-files", "-co", "--exclude-standard", "-z"], cwd=ROOT,
        check=True, capture_output=True, text=True).stdout.split("\0")
    kept = set()
    for name in filter(None, names):
        source, target = os.path.join(ROOT, name), os.path.join(to, name)
        if not os.path.isfile(source):
            continue
        kept.add(name)
        with open(source, "rb") as f:
            data = f.read()
        if os.path.isfile(target):
            with open(target, "rb") as f:
                if f.read() == data:
                    continue
        os.makedirs(os.path.dirname(target), exist_ok=True)
        with open(target, "wb") as f:
            f.write(data)
    # A source deleted or renamed must not be compiled any more.
    for framework in FRAMEWORKS:
        for folder, dirs, files in os.walk(os.path.join(to, framework)):
            dirs[:] = [d for d in dirs if d != "build"]
            for file in files:
                path = os.path.join(folder, file)
                if os.path.relpath(path, to) not in kept:
                    os.remove(path)


def run(command, log, env, cwd):
    """Runs a command, its output in a log; returns whether it passed."""
    with open(log, "w", encoding="utf-8") as out:
        return subprocess.run(command, cwd=cwd, env=env, stdout=out,
                              stderr=subprocess.STDOUT).returncode == 0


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
    parser.add_argument("--floor", type=float, default=0)
    args = parser.parse_args()
    to = os.path.realpath(os.path.abspath(args.dir))
    profiles = os.path.join(to, "profiles")
    os.makedirs(to, exist_ok=True)
    copy_sources(to)
    shutil.rmtree(profiles, ignore_errors=True)
    os.makedirs(profiles)
    env = dict(os.environ, QT_QPA_PLATFORM="offscreen",
               CXXFLAGS=FLAGS, LDFLAGS=FLAGS,
               LLVM_PROFILE_FILE=os.path.join(profiles, "%m-%p.profraw"))
    print("building in", to, flush=True)
    if not run(["bmake"], os.path.join(to, "build.log"), env, to):
        sys.exit("the build failed: see " + os.path.join(to, "build.log"))
    binaries = [os.path.join(to, "build", d, "bin")
                for d in os.listdir(os.path.join(to, "build"))][0]
    tests = {
        "model": (["bmake", "test"], os.path.join(to, "Model")),
        # One after another, as they build in one place. solver_scale, a
        # benchmark, is left out: it runs nothing that solver_compare
        # does not, and is slow instrumented.
        "plugins": (["sh", "-e", "-c",
                     "for t in basic_test api_test samples solver_compare; "
                     "do bmake test TEST=$t; done"],
                    os.path.join(to, "Plugins", "libdpp_basic.m")),
        "gui": ([os.path.join(binaries, "draftpad"), "--selftest"], to),
        "python": ([sys.executable, "Clients/python/test_client.py",
                    os.path.join(binaries, "dpserver")], to),
    }
    with concurrent.futures.ThreadPoolExecutor() as pool:
        passed = {name: pool.submit(run, command,
                                    os.path.join(to, name + ".log"), env,
                                    cwd)
                  for name, (command, cwd) in tests.items()}
    failed = [name for name, result in passed.items() if not result.result()]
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
