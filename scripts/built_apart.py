"""Builds a copy of the sources apart, with other flags, and runs every test
there: what test_coverage.py and sanitize.py share. The build in
build/<os>-<arch> is not touched."""

import concurrent.futures
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FRAMEWORKS = ("Model", "Plugins", "Gui")
# A benchmark: it runs nothing that solver_compare does not, and is slow
# with other flags.
LEFT_OUT = {"solver_scale"}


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


def build(to, env):
    """Brings the copy up to date and builds it; stops when it fails."""
    # Those of the bmake that runs the script: a run's results go in a
    # folder of its number, and each test here is a run.
    for name in ("MAKEFLAGS", "MAKELEVEL", "RUN_ID"):
        env.pop(name, None)
    os.makedirs(to, exist_ok=True)
    copy_sources(to)
    print("building in", to, flush=True)
    jobs = "-j" + str(max(1, (os.cpu_count() or 2) // 2))
    if not run(["bmake", jobs], os.path.join(to, "build.log"), env, to):
        sys.exit("the build failed: see " + os.path.join(to, "build.log"))


# @impl 0f87-6b39-07d2-db82
def run_tests(to, env):
    """Runs every test of a copy just built, a log each; returns the names
    of those that failed."""
    jobs = {}
    for folder in ("Model/libdpmodel.m", "Plugins/libdpp_basic.m"):
        where = os.path.join(to, folder)
        names = subprocess.run(["bmake", "-V", "TESTS_CXX"], cwd=where,
                               env=env, capture_output=True, text=True,
                               check=True).stdout.split()
        # One after another, as they build in one place.
        jobs[os.path.basename(folder)] = where, [
            ["bmake", "test", "TEST=" + n] for n in names
            if n not in LEFT_OUT]
    for folder in ("Gui/window.tst", "Plugins/client.tst"):
        jobs[os.path.basename(folder)] = os.path.join(to, folder), [
            ["bmake", "test"]]

    def work(job):
        where, commands = jobs[job]
        failed = []
        for command in commands:
            name = job + "-" + command[-1].replace("TEST=", "")
            log = os.path.join(to, name + ".log")
            passed = run(command, log, env, where)
            print("passed" if passed else "FAILED", name, flush=True)
            if not passed:
                failed.append(log)
        return failed

    with concurrent.futures.ThreadPoolExecutor() as pool:
        return sum(pool.map(work, jobs), [])
