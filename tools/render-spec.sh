#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (c) 2026 Dirk Reich (DO1XX)
#
# Render SPEC.md to HTML and PDF with a title page.
#
#   tools/render-spec.sh [output directory]
#
# Output: tern-spec.html (one self-contained file) and tern-spec.pdf in the
# output directory, by default ./output. The HTML is made
# by tools/render_spec.py (Python 3, no packages). The PDF is printed from
# the HTML by a Chrome or Chromium in headless mode; set CHROME to its path
# when it is not found. Without a browser only the HTML is written.
set -eu

root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$root/output}
mkdir -p "$out"
out=$(cd "$out" && pwd)

python3 "$root/tools/render_spec.py" "$root/SPEC.md" "$out/tern-spec.html"

chrome=${CHROME:-}
if [ -z "$chrome" ]; then
    for c in \
        "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome" \
        "/Applications/Chromium.app/Contents/MacOS/Chromium" \
        "$(command -v chromium 2>/dev/null || true)" \
        "$(command -v chromium-browser 2>/dev/null || true)" \
        "$(command -v google-chrome 2>/dev/null || true)"; do
        if [ -n "$c" ] && [ -x "$c" ]; then chrome=$c; break; fi
    done
fi
if [ -z "$chrome" ]; then
    echo "no Chrome or Chromium found (set CHROME): PDF not written" >&2
    exit 0
fi

profile=$(mktemp -d)
trap 'rm -rf "$profile"' EXIT
"$chrome" --headless=new --disable-gpu --no-first-run --user-data-dir="$profile" \
    --no-pdf-header-footer --print-to-pdf="$out/tern-spec.pdf" \
    "file://$out/tern-spec.html" >/dev/null 2>&1
if [ ! -s "$out/tern-spec.pdf" ]; then
    echo "the browser wrote no PDF" >&2
    exit 1
fi
echo "$out/tern-spec.pdf: $(($(wc -c < "$out/tern-spec.pdf") / 1024)) kB"
