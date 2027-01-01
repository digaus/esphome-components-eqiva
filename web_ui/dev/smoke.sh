#!/bin/bash
# Smoke test of the web UI demo (Linux/macOS, also runs in CI): renders every screenshot state of shots.js
# in headless Chrome against web_ui/demo/ (served by serve.py) without keeping the images. A state passes when
# shots.js logs "SHOT <name> ready ... mock=1" and the page logs no "Uncaught" and no "SHOT <name> MISSING".
# Afterwards serve.py's access log must show the static files and nothing else (no /events, no POST: the
# demo never reaches a server). Run from anywhere:
#   bash web_ui/dev/smoke.sh                 CHROME=<path> overrides the browser
# Prints OK/FAIL per state and "smoke: <ok>/<total> ok"; exit 1 on any failure.
set -u
cd "$(dirname "$0")/../.." || exit 1
MAC_CHROME="/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
if [ -z "${CHROME:-}" ]; then
  if [ -x "$MAC_CHROME" ]; then CHROME=$MAC_CHROME; else CHROME=google-chrome; fi
fi
PORT=8790
W=$(mktemp -d)
ACCESS="$W/access.log"

python3 -I web_ui/dev/serve.py "$PORT" "$ACCESS" > "$W/serve.log" 2>&1 &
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
: > "$ACCESS"   # forget the readiness polls: from here on only Chrome's requests count

# Every state of shots.js, with all parts of the demo (pairing: the setup wizard).
STATES="lock lock-dark lock-de users user-editor fingerprint finger-access schedule settings connection mounting door log homekit matter general firmware pairing"
ok=0; total=0; fail=0
for name in $STATES; do
  total=$((total + 1))
  query="set=finger+fw+homekit+matter+demo"
  [ "$name" = pairing ] && query="mode=unpaired&set=demo"
  log="$W/$name.chrome.log"
  "$CHROME" --headless=new --no-sandbox --disable-gpu --lang=en-US --accept-lang=en-US --enable-logging=stderr --v=0 \
    --user-data-dir="$W/prof-$name" --window-size=500,1400 --timeout=9000 --screenshot="$W/$name.png" \
    "http://127.0.0.1:$PORT/web_ui/demo/?$query&shot=$name#schloss" > "$log" 2>&1
  ready=$(grep -o -E "SHOT $name ready h=[0-9]+ posts=-?[0-9]+ mock=[01]" "$log" | tail -1)
  why=""
  if [ -z "$ready" ]; then why="no 'SHOT $name ready'"
  elif [ "${ready##*mock=}" != 1 ]; then why="fetch is not the demo mock ($ready)"
  elif grep -q -E "Uncaught|SHOT $name MISSING" "$log"; then why="error or missing element"
  elif [ "$name" = log ]; then
    posts=$(echo "$ready" | sed -E 's/.*posts=(-?[0-9]+).*/\1/')
    [ "$posts" -ge 1 ] || why="no request reached the mock ($ready)"
  fi
  if [ -z "$why" ]; then
    ok=$((ok + 1)); echo "OK $name"
  else
    fail=1; echo "FAIL $name: $why"
    grep -o -E '"(SHOT [^"]*|[^"]*Uncaught[^"]*)"' "$log" | head -5
  fi
done

# R3: the server saw the static files (positive proof the log works) and nothing else.
for f in /web_ui/demo/demo-mock.js /web_ui/eqiva-ui.js; do
  grep -q -x -F "GET $f" "$ACCESS" || { fail=1; echo "FAIL access log: no GET $f"; }
done
other=$(grep -v -E '^GET (/web_ui/|/delay\?|/favicon\.ico$)' "$ACCESS" 2>/dev/null)
if [ -n "$other" ]; then
  fail=1; echo "FAIL access log: requests other than static files:"; echo "$other" | sort | uniq -c | head -10
fi

echo "smoke: $ok/$total ok"
exit $fail
