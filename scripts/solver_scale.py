#!/usr/bin/env python3
"""How the constraint solver scales with the number of constraints.

Runs the cases of the solver_scale test program one after the other, each
in a process of its own, stopped when it takes too long or too much
memory, and prints a table. What was not measured is estimated from the
growth between the last two sizes that were, and marked with "~": on the
low side, as the growth itself still rises with the size. A size whose
estimate is over the limits is not started.

`bmake scale` in Plugins/libdpp_basic.m builds the program and runs this.
"""

import argparse
import math
import os
import subprocess
import sys
import tempfile
import time

SIZES = [10, 100, 1000, 2000, 4000]  # constraints of a chain
FLOORS = [1, 5, 20]  # of a building of 20 flats a floor
WHAT = ["check", "edit", "all"]


def resident(pid):
    """The memory of a process now, in MB (0 when it cannot be told)."""
    try:
        out = subprocess.run(["ps", "-o", "rss=", "-p", str(pid)],
                             capture_output=True, text=True).stdout
        return int(out.strip() or 0) / 1024
    except (OSError, ValueError):
        return 0


def run(program, case, seconds, memory):
    """The measures of a case, and why it was stopped, if it was."""
    stopped = None
    with tempfile.TemporaryDirectory() as work, \
            tempfile.TemporaryFile("w+") as out:
        p = subprocess.Popen([os.path.abspath(program), case],
                             stdout=out, stderr=subprocess.STDOUT,
                             cwd=work)
        try:
            start = time.monotonic()
            while p.poll() is None:
                if time.monotonic() - start > seconds:
                    stopped = f"stopped after {seconds:g} s"
                elif resident(p.pid) > memory:
                    stopped = f"stopped above {memory:g} MB"
                if stopped:
                    break
                time.sleep(0.05)
        finally:
            if p.poll() is None:
                p.kill()
            p.wait()
        out.seek(0)
        text = out.read()
    measures = {}
    for line in text.splitlines():
        if line.startswith("SCALE "):
            m = dict(kv.split("=") for kv in line.split()[1:])
            measures[m["what"]] = m
    if p.returncode and not stopped:
        sys.exit(f"{case} failed:\n{text}")
    return measures, stopped


def estimate(past, size):
    """Seconds and MB at a size, from the last two measured, or None."""
    if len(past) < 2:
        return None
    (n0, s0, mb0), (n1, s1, mb1) = past[-2:]
    far = math.log(size / n1) / math.log(n1 / n0)
    return s1 * (s1 / s0) ** far, mb1 * (mb1 / mb0) ** far


def seconds_text(s):
    if s < 1:
        return f"{s * 1000:.1f} ms"
    return f"{s:.1f} s" if s < 120 else f"{s / 60:.0f} min"


def table(prefix, what, sizes, args, rows):
    """Runs the cases of a prefix, printing the measures as they come."""
    print(f"{what:>11} {'variables':>9}  {'what':<5} "
          f"{'iterations':>10} {'time':>10} {'growth':>7} {'peak MB':>8}")
    known = {w: [] for w in WHAT}  # (size, seconds, MB), measured
    for size in sizes:
        first = estimate(known[WHAT[0]], size)
        if first and first[0] > args.seconds:
            measures, stopped = {}, f"not run: over {args.seconds:g} s"
        elif first and first[1] > args.memory:
            measures, stopped = {}, f"not run: over {args.memory:g} MB"
        else:
            measures, stopped = run(args.program, f"{prefix}_{size}",
                                    args.seconds, args.memory)
        for w in WHAT:
            past = known[w]
            m = measures.get(w)
            if m:
                s, mb = float(m["seconds"]), float(m["peak_mb"])
                growth = ""
                if past:
                    n0, s0, _ = past[-1]
                    power = math.log(s / s0) / math.log(size / n0)
                    growth = f"n^{power:.1f}"
                past.append((size, s, mb))
                rows.append(",".join(m[k] for k in (
                    "constraints", "variables", "equations", "what",
                    "iterations", "seconds", "peak_mb")))
                print(f"{size:>11} {m['variables']:>9}  {w:<5} "
                      f"{m['iterations']:>10} {seconds_text(s):>10} "
                      f"{growth:>7} {mb:>8.0f}", flush=True)
            elif estimate(past, size):
                s, mb = estimate(past, size)
                print(f"{size:>11} {'':>9}  {w:<5} {'':>10} "
                      f"{'~' + seconds_text(s):>10} {'':>7} "
                      f"{f'~{mb:.0f}':>8}", flush=True)
            else:
                print(f"{size:>11} {'':>9}  {w:<5} {'':>10} {'?':>10}")
        if stopped:
            print(f"{size:>11} {stopped}; ~ is an estimate, on the low "
                  "side (--seconds, --memory)", flush=True)


def main():
    a = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    a.add_argument("program", help="the solver_scale test program")
    a.add_argument("--seconds", type=float, default=300,
                   help="the longest a size may take (300)")
    a.add_argument("--memory", type=float, default=4000,
                   help="the most memory it may take, in MB (4000)")
    a.add_argument("--sizes", type=int, nargs="+", choices=SIZES,
                   default=SIZES)
    a.add_argument("--floors", type=int, nargs="*", choices=FLOORS,
                   default=FLOORS)
    a.add_argument("--csv", help="a file to write the measures to")
    args = a.parse_args()

    print("check: solved already, only analysed; edit: the last dimension "
          "changed;\nall: every point moved off its place. Peak memory is "
          "that of the process so far.\n")
    rows = ["constraints,variables,equations,what,iterations,seconds,peak_mb"]
    table("scale", "constraints", sorted(args.sizes), args, rows)
    if args.floors:
        print("\nA building of 20 flats a floor, 829 constraints and 4610 "
              "features each:\n")
        table("building", "floors", sorted(args.floors), args, rows)
    if args.csv:
        with open(args.csv, "w") as f:
            f.write("\n".join(rows) + "\n")


if __name__ == "__main__":
    main()
