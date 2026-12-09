#!/usr/bin/env python3
"""Structural tests for script2squirrel. No Squirrel interpreter required."""
import pathlib, subprocess, sys, json, re

HERE = pathlib.Path(__file__).resolve().parent
TOOL = HERE.parent / 'script2squirrel.py'

CASES = [
    ('sample_basic.txt', [
        'CS.declareCounterPersistent("MyCounter")',
        'CS.onEvent("FactionTurnStart", function(ctx) {',
        'CS.compareCounter("MyCounter", "==", 0)',
        'CS.incCounter("MyCounter", 1)',
        'CS.consoleCommand("add_money 500")',
        'CS.historicEvent("MY_EVENT")',
        'while (CS.compareCounter("MyCounter", "<", 5)) {',
        'return;',
    ], 0),
    ('sample_complex.txt', [
        'CS.onEvent("CharacterTurnStart", function(ctx) {',
        'CS.compareCounter("Threshold", ">", 1)',
        'CS.commandBlock("spawn_army"',
        'CS.command("mystery_command with some args");',
        'CS.onConditions(function(ctx) {',
        'if (!(CS.compareCounter("Threshold", "==", 1))) {',
    ], 1),
]

def balanced(text):
    pairs = {'(': ')', '{': '}', '[': ']'}
    stack = []
    for c in re.sub(r'"(?:\\.|[^"])*"', '""', text):
        if c in pairs: stack.append(pairs[c])
        elif c in pairs.values():
            if not stack or stack.pop() != c: return False
    return not stack

failures = 0
for name, needles, min_unsupported in CASES:
    src = HERE / name
    out = HERE / (name.replace('.txt', '.nut'))
    rep = HERE / (name.replace('.txt', '.report.json'))
    r = subprocess.run([sys.executable, str(TOOL), str(src), str(out), '--report', str(rep)],
                       capture_output=True, text=True)
    if r.returncode != 0:
        print(f'FAIL {name}: converter failed: {r.stderr}'); failures += 1; continue
    text = out.read_text(encoding='utf-8')
    for needle in needles:
        if needle not in text:
            print(f'FAIL {name}: missing expected emission: {needle}'); failures += 1
    if not balanced(text):
        print(f'FAIL {name}: unbalanced delimiters in output'); failures += 1
    report = json.loads(rep.read_text())
    if len(report['unsupported']) < min_unsupported:
        print(f'FAIL {name}: expected >= {min_unsupported} unsupported items, got {len(report["unsupported"])}'); failures += 1
    if 'return {};' not in text:
        print(f'FAIL {name}: output does not return a module table'); failures += 1
    print(('ok  ' if failures == 0 else 'FAIL') + f' {name} -> {out.name}')

print('FAILURES:', failures)
sys.exit(1 if failures else 0)
