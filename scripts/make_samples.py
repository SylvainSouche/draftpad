#!/usr/bin/env python3
"""Makes the sample drawings again: runs each script of test/samples and
saves the drawing it makes beside it.

    python3 scripts/make_samples.py build/macos-arm64/bin/dpserver [NAME]...
"""
import argparse
import sys
from pathlib import Path

# @impl 0f87-6b2a-791a-633a
ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "Clients" / "python"))
from draftpad import Client  # noqa: E402


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    p.add_argument("dpserver")
    p.add_argument("names", nargs="*", help="samples to make; all if none")
    args = p.parse_args()
    scripts = sorted((ROOT / "test" / "samples").glob("*/*.lua"))
    unknown = set(args.names) - {s.stem for s in scripts}
    if unknown:
        p.error("no such sample: " + ", ".join(sorted(unknown)))
    for script in scripts:
        if args.names and script.stem not in args.names:
            continue
        out = script.with_suffix(".json")
        with Client.start(args.dpserver) as dp:
            dp.script.run(code=script.read_text(encoding="utf-8"),
                          name=script.name)
            solved = dp.solver.solve()
            dp.document.save(path=str(out), force=True)
            count = len(dp.feature.list())
        print(f"{out.relative_to(ROOT)}: {count} features, "
              f"{solved['dof']} degrees of freedom")


if __name__ == "__main__":
    main()
