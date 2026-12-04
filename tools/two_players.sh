#!/bin/bash
# Opens two Chrome windows with separate profiles, for testing a WormNET game
# on one machine: each window has its own OPFS copy of the game and its own
# registry (nickname). Your normal Chrome profile is not touched.
#
#   tools/two_players.sh [URL]          default http://127.0.0.1:8080/
#
# The server must already be running (tools/serve_web.py --serve). The first
# start of each profile downloads the game files and then decodes them in the
# background for a minute or two; wait in the menus before starting a match.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
URL="${1:-http://127.0.0.1:8080/}"
CHROME="${CHROME:-$(command -v google-chrome || command -v google-chrome-stable || command -v chromium || command -v chromium-browser)}"
[ -n "$CHROME" ] || { echo "Chrome/Chromium not found; set CHROME=/path/to/chrome" >&2; exit 1; }
for player in 1 2; do
  dir="$ROOT/build/players/player$player"
  mkdir -p "$dir"
  "$CHROME" --user-data-dir="$dir" --no-first-run --no-default-browser-check \
    --new-window "$URL" > /dev/null 2>&1 &
done
echo "Opened two players at $URL (profiles in build/players/)."
echo "Give them different nicknames (Network screen) before joining."
