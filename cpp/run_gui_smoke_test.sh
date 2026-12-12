#!/usr/bin/env bash
# Headless smoke test for the Linux GUI: auto-convert a sample and verify the output.
set -eu
cd "$(dirname "$0")/.."
GUI=cpp/totalwar-script-converter-gui-linux-x86_64
[ -x "$GUI" ] || { echo "build the GUI first: ./cpp/build.sh"; exit 1; }
if [ -z "${DISPLAY:-}" ]; then
    if command -v xvfb-run >/dev/null 2>&1; then
        exec xvfb-run -a "$0" "$@"
    fi
    echo "no DISPLAY and no xvfb-run available"; exit 1
fi
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"$GUI" tests/sample_basic.txt "$tmp/out.nut" --auto >/dev/null 2>&1 &
pid=$!
for _ in $(seq 1 60); do [ -s "$tmp/out.nut" ] && break; sleep 0.2; done
kill "$pid" 2>/dev/null || true
wait "$pid" 2>/dev/null || true
if [ -s "$tmp/out.nut" ] && grep -q "CS.onEvent" "$tmp/out.nut"; then
    echo "GUI smoke test OK ($(wc -l < "$tmp/out.nut") output lines)"
else
    echo "GUI SMOKE TEST FAILED"; exit 1
fi
