#!/usr/bin/env bash
# Compare the native converter against the Python reference implementation.
# Runs structural checks, exact output/report parity on the sample scripts and a
# generated large fixture, then prints a timing comparison.
set -eu
cd "$(dirname "$0")/.."
PY=python3
NATIVE=cpp/totalwar-script-converter
[ -x "$NATIVE" ] || { echo "build the native binary first: cpp/build.sh"; exit 1; }

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/py" "$tmp/native"
fail=0
for f in tests/sample_basic.txt tests/sample_complex.txt tests/sample_constructs.txt tests/sample_mappings.txt tests/sample_optimize.txt tests/sample_aggressive.txt; do
    n=$(basename "$f" .txt)
    for mode in "" "--optimize" "--aggressive" "--factor-helpers"; do
        tag="$n${mode:+_opt}"
        "$PY" totalwar_script_converter.py "$f" "$tmp/py/$tag.nut" --report "$tmp/py/$tag.report.json" $mode > "$tmp/py/$tag.stdout"
        "$NATIVE" "$f" "$tmp/native/$tag.nut" --report "$tmp/native/$tag.report.json" $mode > "$tmp/native/$tag.stdout"
        for s in nut report.json stdout; do
            if ! diff -q "$tmp/py/$tag.$s" "$tmp/native/$tag.$s" >/dev/null; then
                echo "PARITY FAIL $tag.$s"; diff "$tmp/py/$tag.$s" "$tmp/native/$tag.$s" | head -10; fail=1
            fi
        done
    done
done

"$PY" - "$tmp/large.txt" <<'PY'
import sys
out = ["script\n"]
for i in range(4000):
    out.append(f"monitor_event FactionTurnStart FactionType romans_julii\n"
               f"    and I_TurnNumber >= {i % 200}\n"
               f"    and I_CompareCounter c{i % 50} == {i % 5}\n"
               f"    inc_counter c{i % 50} 1\n"
               f"    console_command \"add_money {i % 1000}\"\n"
               f"    historic_event EVENT_{i % 30}\n"
               f"end_monitor\n")
out.append("end_script\n")
open(sys.argv[1], "w", encoding="utf-8").write("".join(out))
PY
"$PY" totalwar_script_converter.py "$tmp/large.txt" "$tmp/py/large.nut" --report "$tmp/py/large.report.json" > "$tmp/py/large.stdout"
"$NATIVE" "$tmp/large.txt" "$tmp/native/large.nut" --report "$tmp/native/large.report.json" > "$tmp/native/large.stdout"
for s in nut report.json stdout; do
    if ! diff -q "$tmp/py/large.$s" "$tmp/native/large.$s" >/dev/null; then
        echo "PARITY FAIL large.$s"; fail=1
    fi
done

python_time=$("$PY" - "$tmp/large.txt" <<'PY'
import subprocess, sys, time
start = time.perf_counter()
subprocess.run([sys.executable, "totalwar_script_converter.py", sys.argv[1], "/dev/null"], check=True, stdout=subprocess.DEVNULL)
print(f"{(time.perf_counter() - start) * 1000:.0f}")
PY
)
native_time=$("$PY" - "$tmp/large.txt" <<'PY'
import subprocess, sys, time
start = time.perf_counter()
subprocess.run(["cpp/totalwar-script-converter", sys.argv[1], "/dev/null"], check=True, stdout=subprocess.DEVNULL)
print(f"{(time.perf_counter() - start) * 1000:.0f}")
PY
)
echo "timing on 28k-line fixture: python ${python_time} ms, native ${native_time} ms"
if [ "$fail" -ne 0 ]; then echo "PARITY FAILURES"; exit 1; fi
echo "native/python parity OK"
