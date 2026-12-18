#!/bin/bash
# Screenshots of the web UI for the README: drives web_ui/demo/ (eqiva-ui.js against the browser mock
# demo-mock.js, served by serve.py) in headless Chrome, one Chrome profile per shot. Run from the repository root:
#   bash web_ui/dev/screenshots.sh            all shots
#   bash web_ui/dev/screenshots.sh lock users  only these
# Output: web_ui/screenshots/<name>.png (500 px wide at 2x). Temp files go to a mktemp directory.
# Every shot must log "SHOT <name> ready" (see shots.js); a missing element, a console error or no
# "ready" fails the run (exit 1).
set -u
cd "$(dirname "$0")/../.." || exit 1
CHROME=${CHROME:-"/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"}
OUT=web_ui/screenshots
PORT=8700
W=$(mktemp -d)
mkdir -p "$OUT"

# One static server for the whole run (no mock logic: the ESP is simulated in the page).
python3 -I web_ui/dev/serve.py "$PORT" > "$W/serve.log" 2>&1 &
SP=$!
trap 'kill "$SP" 2>/dev/null; wait "$SP" 2>/dev/null; rm -rf "$W"' EXIT
for _ in $(seq 25); do
  curl -sf -o /dev/null "http://127.0.0.1:$PORT/web_ui/demo/demo-mock.js" && break
  sleep 0.2
done
curl -sf -o /dev/null "http://127.0.0.1:$PORT/web_ui/demo/demo-mock.js" \
  || { echo "serve.py does not answer on port $PORT:"; cat "$W/serve.log"; exit 1; }
# The answer must come from our server, not from one left running on this port (e.g. another worktree).
kill -0 "$SP" 2>/dev/null || { echo "serve.py exited (port $PORT taken?):"; cat "$W/serve.log"; exit 1; }

# name | page query (demo-mock.js) | window height (settings and the card shots log/firmware: two passes, see below)
SHOTS="
lock|set=finger+fw+demo|1100
lock-dark|set=finger+fw+demo|1100
lock-de|set=finger+fw+demo|1100
users|set=finger+fw+demo|1700
user-editor|set=finger+fw+demo|1300
fingerprint|set=finger+fw+demo|1200
schedule|set=finger+fw+demo|1600
settings|set=finger+fw+demo|1400
log|set=finger+fw+demo|1300
firmware|set=finger+fw+demo|1100
pairing|mode=unpaired&set=demo|1100
"

# shoot <name> <query> <height> <scale>: one screenshot; prints the page height (h=) on success
shoot() {
  local name=$1 query=$2 height=$3 scale=$4
  rm -rf "$W/prof-$name"
  "$CHROME" --headless=new --lang=en-US --accept-lang=en-US --enable-logging=stderr --v=0 --hide-scrollbars \
    --force-device-scale-factor="$scale" --user-data-dir="$W/prof-$name" --window-size=500,"$height" \
    --timeout=9000 --screenshot="$OUT/$name.png" \
    "http://127.0.0.1:$PORT/web_ui/demo/?$query&shot=$name#schloss" > "$W/$name.chrome.log" 2>&1
  local log="$W/$name.chrome.log"
  if ! grep -q "SHOT $name ready" "$log" || grep -q -E "Uncaught|SHOT $name MISSING" "$log"; then
    echo "FAIL $name:"; grep -o -E '"(SHOT [^"]*|[^"]*Uncaught[^"]*)"' "$log" | head -5
    return 1
  fi
  grep -o -E "SHOT $name ready h=[0-9]+" "$log" | sed -E 's/.*h=([0-9]+).*/\1/'
}

fail=0
for line in $SHOTS; do
  IFS='|' read -r name query height <<< "$line"
  if [ $# -gt 0 ] && ! printf '%s\n' "$@" | grep -qx "$name"; then continue; fi
  scale=2
  h=$(shoot "$name" "$query" "$height" "$scale") || { echo "$h"; fail=1; continue; }
  if [ "$name" = settings ]; then
    # Second pass at the page's full height: the whole tab incl. header and bottom nav, no cropping.
    h=$(shoot "$name" "$query" "$h" "$scale") || { echo "$h"; fail=1; continue; }
  fi
  crop=$(grep -o -E "SHOT $name crop=[0-9]+,[0-9]+" "$W/$name.chrome.log" | tail -1 | sed 's/.*crop=//')
  if [ -n "$crop" ]; then
    # Card shot: shoot the whole page, then cut the card out (12 px margin; sips ignores a y offset of 0).
    h=$(shoot "$name" "$query" "$h" "$scale") || { echo "$h"; fail=1; continue; }
    crop=$(grep -o -E "SHOT $name crop=[0-9]+,[0-9]+" "$W/$name.chrome.log" | tail -1 | sed 's/.*crop=//')
    read -r cy ch cw <<< "$(echo "$crop" | awk -F, -v s="$scale" '{ y = ($1 - 12) * s; if (y < 1) y = 1; printf "%d %d %d", y, ($2 + 24) * s, 500 * s }')"
    sips --cropToHeightWidth "$ch" "$cw" --cropOffset "$cy" 0 "$OUT/$name.png" > /dev/null
  fi
  if [ "$(stat -f%z "$OUT/$name.png")" -gt 512000 ]; then
    # Too large for the README: re-shoot at 1.5x (sips -Z would scale the longest side, not the width).
    scale=1.5
    [ "$name" = settings ] && height=$h
    h=$(shoot "$name" "$query" "$height" "$scale") || { echo "$h"; fail=1; continue; }
  fi
  printf '%-12s %s  %s bytes  page h=%s  scale %s\n' "$name" \
    "$(sips -g pixelWidth -g pixelHeight "$OUT/$name.png" | awk '/pixel/ {printf "%s ", $2}')" \
    "$(stat -f%z "$OUT/$name.png")" "$h" "$scale"
done
exit $fail
