#!/usr/bin/env python3
"""Fail if kit/ has been edited. The recomp-kit submodule is a pinned dependency.

    python3 tools/check_kit.py                # kit matches its pin, no local edits
    python3 tools/check_kit.py --upstream     # also: the pin is a commit on upstream main

The pin is a frozen commit on the dogukanduran/recomp-kit fork (branch
wa-web), by decision: stock upstream lacks 32-bit DirectDraw display modes,
which WA's default renderer needs (see PROJECT_STATE.md). --upstream therefore
fails until the pin moves to upstream; it reports that goal, not an error.

Worms-specific behaviour belongs in this repository instead:
  native/            C++ compiled into the kit runtime (see mods/CMakeLists.txt);
                     import shims registered over the kit's, guest hooks
  mods/core/         mod plugins (guest hooks through the mod API)
  tools/, web/       relay/servers and the WA web app
A genuine framework bug goes to upstream recomp-kit as a pull request, after
the user approves it; it is not patched in place here.

tools/build.py runs this before every build.
"""

import argparse
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
KIT = ROOT / "kit"
UPSTREAM_URL = "https://github.com/veritr1x/recomp-kit.git"


def git(*args, cwd=ROOT):
    return subprocess.run(["git", *args], cwd=cwd, capture_output=True, text=True)


def problems(require_upstream=False):
    if not (KIT / ".git").exists():
        yield "kit/ is not checked out (git submodule update --init kit)"
        return
    pinned = git("ls-tree", "HEAD", "kit").stdout.split()
    pinned = pinned[2] if len(pinned) >= 3 else None
    head = git("rev-parse", "HEAD", cwd=KIT).stdout.strip()
    if pinned and head != pinned:
        yield f"kit/ is at {head[:12]} but this repository pins {pinned[:12]}"
    dirty = git("status", "--porcelain", "--untracked-files=normal", cwd=KIT).stdout
    if dirty.strip():
        lines = dirty.strip().splitlines()
        shown = "\n    ".join(lines[:15]) + ("\n    ..." if len(lines) > 15 else "")
        yield f"kit/ has local changes:\n    {shown}"
    if require_upstream and pinned:
        fetch = git("fetch", "--quiet", UPSTREAM_URL, "main", cwd=KIT)
        if fetch.returncode:
            yield f"could not fetch upstream recomp-kit: {fetch.stderr.strip()}"
        elif git("merge-base", "--is-ancestor", pinned, "FETCH_HEAD", cwd=KIT).returncode:
            yield f"pinned kit commit {pinned[:12]} is not on upstream recomp-kit main"


def main(argv=None):
    ap = argparse.ArgumentParser(description=(__doc__ or "").splitlines()[0])
    ap.add_argument("--upstream", action="store_true",
                    help="also require the pinned commit to be on upstream main")
    args = ap.parse_args(argv)
    found = list(problems(args.upstream))
    for p in found:
        print(f"check_kit: {p}", file=sys.stderr)
    if found:
        print("check_kit: kit/ must stay unmodified; put WA behaviour in native/, mods/, "
              "tools/ or web/ (see tools/check_kit.py).", file=sys.stderr)
        return 1
    print("check_kit: kit/ is unmodified")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
