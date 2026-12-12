#!/usr/bin/env python3
"""Structural tests for totalwar-script-converter. No Squirrel interpreter required."""
import pathlib, subprocess, sys, json, re

HERE = pathlib.Path(__file__).resolve().parent
TOOL = HERE.parent / 'totalwar_script_converter.py'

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
    ('sample_mappings.txt', [
        'CS.isPlayerTurn(ctx)',
        'CS.compareTreasury(ctx, ">=", 1000)',
        'CS.settlementOwner(ctx, "Rome", "romans_julii")',
        'CS.settlementBuildingExists(ctx, "barracks", ">=")',
        'CS.setFactionStanding("romans_julii", "romans_senate", 0.5);',
        'CS.killCharacter("some_guy");',
        'CS.setEventCounter("my_event", 1);',
        'CS.giveTrait("some_guy", "GoodCommander", 2);',
    ], 0),
    ('sample_constructs.txt', [
        'CS.forEach("settlement", "faction", "romans_julii", function(item, ctx) {',
        'while (!(CS.compareCounter("BuildCounter", ">=", 3))) {',
        'CS.holdingWhile(function() { return CS.compareCounter("BuildCounter", "<", 5); },',
        'CS.setLabel("done_label");',
        'CS.goto("done_label");',
        'CS.consoleCommand("\\"from_include\\"");',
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

# The old Python filename is a compatibility wrapper during the rename.
r = subprocess.run([sys.executable, str(HERE.parent / 'script2squirrel.py'), '--version'],
                   capture_output=True, text=True)
if r.returncode != 0 or 'totalwar-script-converter' not in r.stdout:
    print('FAIL legacy alias script2squirrel.py --version'); failures = 1
else:
    print('ok   legacy alias script2squirrel.py --version')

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

# --optimize: dead code after terminate/return is removed, empty monitors dropped,
# and the optimization stats are reported.
r = subprocess.run([sys.executable, str(TOOL), str(HERE / 'sample_optimize.txt'),
                    str(HERE / 'sample_optimize.nut'), '--report', str(HERE / 'sample_optimize.report.json'),
                    '--optimize'], capture_output=True, text=True)
if r.returncode != 0:
    print(f'FAIL optimize: converter failed: {r.stderr}'); failures += 1
else:
    opt_text = (HERE / 'sample_optimize.nut').read_text()
    opt_report = json.loads((HERE / 'sample_optimize.report.json').read_text())
    for gone in ('unreachable_after_terminate', 'unreachable_after_return'):
        if gone in opt_text:
            print(f'FAIL optimize: dead statement survived: {gone}'); failures += 1
    stats = opt_report.get('optimizations', {})
    if stats.get('dead_statements', 0) < 3 or stats.get('empty_monitors', 0) < 1 or stats.get('trailing_returns', 0) < 2:
        print(f'FAIL optimize: unexpected stats {stats}'); failures += 1
    if 'optimized:' not in r.stdout:
        print('FAIL optimize: stdout does not report optimizations'); failures += 1
    if not failures:
        print('ok   --optimize removes dead code and reports stats')

# --aggressive: unused counters dropped, duplicate monitors merged.
r = subprocess.run([sys.executable, str(TOOL), str(HERE / 'sample_aggressive.txt'),
                    str(HERE / 'sample_aggressive.nut'), '--report', str(HERE / 'sample_aggressive.report.json'),
                    '--aggressive'], capture_output=True, text=True)
if r.returncode != 0:
    print(f'FAIL aggressive: converter failed: {r.stderr}'); failures += 1
else:
    agg_text = (HERE / 'sample_aggressive.nut').read_text()
    agg_report = json.loads((HERE / 'sample_aggressive.report.json').read_text())
    if 'UnusedCounter' in agg_text:
        print('FAIL aggressive: unused counter declaration survived'); failures += 1
    stats = agg_report.get('optimizations', {})
    if stats.get('unused_counters', 0) < 1 or stats.get('merged_monitors', 0) < 2:
        print(f'FAIL aggressive: unexpected stats {stats}'); failures += 1
    if 'aggressive:' not in r.stdout:
        print('FAIL aggressive: stdout does not report aggressive stats'); failures += 1
    if not failures:
        print('ok   --aggressive drops unused counters and merges duplicate monitors')

# --suggest-factoring: detects monitors differing only in parameter-like tokens and prints a template.
r = subprocess.run([sys.executable, str(TOOL), str(HERE / 'sample_factoring.txt'),
                    str(HERE / 'sample_factoring.nut'), '--suggest-factoring'],
                   capture_output=True, text=True)
if r.returncode != 0:
    print(f'FAIL suggest-factoring: converter failed: {r.stderr}'); failures += 1
else:
    out = r.stdout
    for needle in ('factoring: 1 candidate group(s); 3 monitors',
                   'p0 = romans_julii, romans_scipii, macedon',
                   'FactionType {p0}',
                   'console_command "add_money {p0}, 1000"'):
        if needle not in out:
            print(f'FAIL suggest-factoring: missing {needle!r}'); failures += 1
    if 'ok ' in '' and not failures:
        pass
    if not failures:
        print('ok   --suggest-factoring detects parameterizable monitor group')

# --factor-helpers: emits a helper function + calls for literal-only differences.
r = subprocess.run([sys.executable, str(TOOL), str(HERE / 'sample_factoring.txt'),
                    str(HERE / 'sample_factoring.nut'), '--report', str(HERE / 'sample_factoring.report.json'),
                    '--factor-helpers'], capture_output=True, text=True)
if r.returncode != 0:
    print(f'FAIL factor-helpers: converter failed: {r.stderr}'); failures += 1
else:
    factored_text = (HERE / 'sample_factoring.nut').read_text()
    factored_report = json.loads((HERE / 'sample_factoring.report.json').read_text())
    if 'function __s2s_monitor_factory_0' not in factored_text:
        print('FAIL factor-helpers: helper function missing'); failures += 1
    if factored_text.count('__s2s_monitor_factory_0(') < 4:
        print('FAIL factor-helpers: expected helper definition + 3 calls'); failures += 1
    if factored_report.get('factored') != {'helpers': 1, 'monitors': 3}:
        print(f'FAIL factor-helpers: unexpected report {factored_report.get("factored")}'); failures += 1
    if 'factored: 1 helper(s), 3 monitor(s) replaced' not in r.stdout:
        print('FAIL factor-helpers: stdout summary missing'); failures += 1
    if not failures:
        print('ok   --factor-helpers emits helper function and calls')

# include_script: report must list the included file and its contents must be inlined.
report = json.loads((HERE / 'sample_constructs.report.json').read_text())
if report.get('included') != ['sample_included.txt']:
    print(f'FAIL include: expected included=[sample_included.txt], got {report.get("included")}'); failures += 1
else:
    print('ok   include_script inlined and reported')

# --strict must fail (exit 2) when unmapped items exist.
r = subprocess.run([sys.executable, str(TOOL), str(HERE / 'sample_complex.txt'),
                    str(HERE / 'strict_out.nut'), '--strict'], capture_output=True, text=True)
if r.returncode != 2:
    print(f'FAIL strict: expected exit 2, got {r.returncode}'); failures += 1
else:
    print('ok   --strict exits 2 on unmapped items')

# --check must parse/report without writing an output file.
check_out = HERE / 'check_should_not_exist.nut'
if check_out.exists():
    check_out.unlink()
r = subprocess.run([sys.executable, str(TOOL), str(HERE / 'sample_constructs.txt'), '--check'],
                   capture_output=True, text=True)
if r.returncode != 0 or check_out.exists() or 'monitors:' not in r.stdout:
    print(f'FAIL check: rc={r.returncode} output_written={check_out.exists()} stdout={r.stdout!r}'); failures += 1
else:
    print('ok   --check parses and reports only')

print('FAILURES:', failures)
sys.exit(1 if failures else 0)
