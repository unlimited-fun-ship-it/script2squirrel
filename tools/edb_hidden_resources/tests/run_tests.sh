#!/usr/bin/env bash
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

make -C "$ROOT" --no-print-directory edb_hidden_resources >/dev/null
TOOL="$ROOT/edb_hidden_resources"
EDB="$HERE/fixtures/export_descr_buildings.txt"
SCRIPT="$HERE/fixtures/campaign_script.txt"

"$TOOL" --edb "$EDB" --list > "$TMP/list.txt"
diff -u "$HERE/fixtures/expected_list.txt" "$TMP/list.txt"

"$TOOL" --edb "$EDB" --script "$SCRIPT" --output "$TMP/out.txt" --quiet
diff -u "$HERE/fixtures/expected_campaign_script.txt" "$TMP/out.txt"

# stdout mode must produce the same script, with the summary on stderr only.
"$TOOL" --edb "$EDB" --script "$SCRIPT" --quiet > "$TMP/stdout.txt"
diff -u "$HERE/fixtures/expected_campaign_script.txt" "$TMP/stdout.txt"

echo "edb_hidden_resources tests: OK"
