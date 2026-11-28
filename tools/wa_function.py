#!/usr/bin/env python3
"""Locate a guest function in local Ghidra exports and generated translations."""
from __future__ import annotations

import argparse
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("address", help="guest VA, e.g. 0x005a2790")
    parser.add_argument("--root", type=Path, default=ROOT)
    args = parser.parse_args()
    root = args.root.resolve()
    value = int(args.address, 0)
    hex8 = f"{value:08x}"
    patterns = (re.compile(rf"(?i)(?<![0-9a-f])(?:0x)?{hex8}(?![0-9a-f])"),
                re.compile(rf"(?i)(?<![0-9a-f]){hex8[-6:]}(?![0-9a-f])"))
    dirs = [root / "analysis" / "WA.exe", root / "analysis" / "ghidra",
            root / "build" / "recomp" / "gen"]
    found = 0
    for directory in dirs:
        if not directory.exists():
            continue
        for path in directory.rglob("*"):
            if not path.is_file() or path.suffix.lower() not in {".c", ".cc", ".cpp", ".h", ".txt", ".tsv", ".csv", ".json", ".xml", ".asm"}:
                continue
            try:
                with path.open(errors="replace") as stream:
                    for number, line in enumerate(stream, 1):
                        if any(p.search(line) for p in patterns):
                            print(f"{path.relative_to(root)}:{number}:{line.rstrip()[:300]}")
                            found += 1
                            if found >= 80:
                                print("... capped at 80 matches; narrow the query/export")
                                return 0
            except OSError:
                continue
    if not found:
        print(f"No exported/generated mapping found for 0x{hex8}. Check Ghidra export path and generated build.")
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
