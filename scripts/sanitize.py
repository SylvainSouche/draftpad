#!/usr/bin/env python3
"""Runs every test with the address and undefined behavior sanitizers.

    python3 scripts/sanitize.py [--dir DIR]

Builds a copy of the sources in DIR (build/sanitize) with them, and runs the
unit tests, the window's and the Python client's there: memory misused, or
an operation that C++ does not define, fails the test that did it. The build
in build/<os>-<arch> is not touched. `bmake sanitize` runs this.
"""

import argparse
import os
import sys

from built_apart import ROOT, build, run_tests

# Optimized, for Eigen: the solver is many times slower without.
FLAGS = ("-O1 -g -fsanitize=address,undefined "
         "-fno-sanitize-recover=undefined -fno-omit-frame-pointer")


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--dir",
                        default=os.path.join(ROOT, "build", "sanitize"))
    args = parser.parse_args()
    to = os.path.realpath(os.path.abspath(args.dir))
    # Not what is still held at the end: Qt and the fonts keep much.
    env = dict(os.environ, QT_QPA_PLATFORM="offscreen", CXXFLAGS=FLAGS,
               LDFLAGS=FLAGS, ASAN_OPTIONS="detect_leaks=0")
    build(to, env)
    failed = run_tests(to, env)
    if failed:
        sys.exit("tests failed, see:\n" + "\n".join(failed))


if __name__ == "__main__":
    main()
