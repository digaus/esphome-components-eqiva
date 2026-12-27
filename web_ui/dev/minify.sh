#!/bin/bash
# Writes web_ui/eqiva-ui.min.js: the web UI without comments and with short local names, for boards with little
# flash (js_include: eqiva-ui.min.js). Needs Node.js (npx loads terser). Run it after every change of eqiva-ui.js:
#   bash web_ui/dev/minify.sh            write the file
#   bash web_ui/dev/minify.sh --check    only check that it is up to date (exit 1 if not)
set -euo pipefail
cd "$(dirname "$0")/.."
OUT=$(mktemp)
trap 'rm -f "$OUT"' EXIT
npx --yes terser@5.51.4 eqiva-ui.js --compress --mangle --output "$OUT"
if [ "${1:-}" = --check ]; then
  cmp -s "$OUT" eqiva-ui.min.js || { echo "eqiva-ui.min.js is outdated: bash web_ui/dev/minify.sh"; exit 1; }
  echo "eqiva-ui.min.js is up to date"
else
  cat "$OUT" > eqiva-ui.min.js
  echo "eqiva-ui.min.js: $(wc -c < eqiva-ui.min.js | tr -d ' ') bytes, gzip $(gzip -9 -c eqiva-ui.min.js | wc -c | tr -d ' ')"
fi
