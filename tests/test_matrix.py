#!/usr/bin/env python3
"""Golden source -> target matrix tests for the profile-driven converter."""
import json
import pathlib
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
TOOL = ROOT / 'totalwar_script_converter.py'
MATRIX = ROOT / 'tests' / 'matrix'

CASES = [
    ('rr_to_rex_text', 'rr-text', 'rex-text', ['--edb', 'edb.txt', '--resources', 'resources.txt'], 'expected.txt'),
    ('rex_to_rr_text', 'rex-text', 'rr-text', [], 'expected.txt'),
    ('rtw_to_rex_text', 'rtw-text', 'rex-text', [], 'expected.txt'),
    ('rr_to_squirrel', 'rr-text', 'rex-squirrel', ['--edb', 'edb.txt'], 'expected.nut'),
    ('rtw_to_squirrel', 'rtw-text', 'rex-squirrel', [], 'expected.nut'),
    ('rtw_to_lua', 'rtw-text', 'lua', [], 'expected.lua'),
    ('rr_to_lua', 'rr-text', 'lua', ['--edb', 'edb.txt', '--resources', 'resources.txt'], 'expected.lua'),
    ('m2tw_to_rex_squirrel', 'm2tw-text', 'rex-squirrel', [], 'expected.nut'),
    ('m2tw_to_lua', 'm2tw-text', 'lua', [], 'expected.lua'),
    ('rtw_to_m2ex_squirrel', 'rtw-text', 'm2ex-squirrel', [], 'expected.nut'),
    ('else_control_flow', 'rtw-text', 'rex-text', [], 'expected.txt'),
]

failures = 0
with tempfile.TemporaryDirectory() as tmp:
    tmp_path = pathlib.Path(tmp)
    for name, source, target, extra, expected_name in CASES:
        case = MATRIX / name
        out = tmp_path / (name + ('_out.nut' if expected_name.endswith('.nut') else '_out.txt'))
        report = tmp_path / (name + '.json')
        command = [sys.executable, str(TOOL), '--from', source, '--to', target,
                   '--report', str(report), str(case / 'source.txt'), str(out)]
        for index, value in enumerate(extra):
            if value in ('edb.txt', 'resources.txt'):
                extra[index] = str(case / value)
        command[2:2] = extra
        result = subprocess.run(command, capture_output=True, text=True)
        if result.returncode != 0:
            print(f'FAIL {name}: exit {result.returncode}: {result.stderr.strip()}')
            failures += 1
            continue
        expected = (case / expected_name).read_text(encoding='utf-8')
        actual = out.read_text(encoding='utf-8')
        if actual != expected:
            print(f'FAIL {name}: output differs from {expected_name}')
            failures += 1
        else:
            print(f'ok   {name}: {source} -> {target}')
        data = json.loads(report.read_text(encoding='utf-8'))
        if data.get('source_profile') != source or data.get('target_profile') != target:
            print(f'FAIL {name}: report profile fields are wrong')
            failures += 1
        if 'unsupported' not in data:
            print(f'FAIL {name}: report has no unsupported field')
            failures += 1

# Every supported text source -> every supported text/Squirrel target.
text_profiles = ['rtw-text', 'rex-text', 'rr-text', 'm2tw-text']
targets = ['rtw-text', 'rex-text', 'rr-text', 'm2tw-text', 'lua', 'rex-squirrel', 'm2ex-squirrel']
with tempfile.TemporaryDirectory() as pair_tmp:
    pair_path = pathlib.Path(pair_tmp)
    for source in text_profiles:
        for target in targets:
            out = pair_path / f'all_{source}_to_{target}.out'
            r = subprocess.run([sys.executable, str(TOOL), '--from', source, '--to', target,
                                str(MATRIX / 'rtw_to_rex_text' / 'source.txt'), str(out)],
                               capture_output=True, text=True)
            if r.returncode != 0 or not out.is_file() or out.stat().st_size == 0:
                print(f'FAIL all-pairs {source} -> {target}: {r.stderr.strip()}')
                failures += 1
print(f'ok   all supported profiles: {len(text_profiles)} sources x {len(targets)} targets')

r = subprocess.run([sys.executable, str(TOOL), '--list-profiles'], capture_output=True, text=True)
if r.returncode != 0 or 'rtw-text' not in r.stdout or 'rex-squirrel' not in r.stdout:
    print('FAIL --list-profiles')
    failures += 1
else:
    print('ok   --list-profiles')

r = subprocess.run([sys.executable, str(TOOL), '--from', 'rtw-bi-text', '--to', 'rex-squirrel',
                    str(MATRIX / 'rtw_to_squirrel' / 'source.txt'), '/dev/null'],
                   capture_output=True, text=True)
if r.returncode == 0:
    print('FAIL unsupported profile pair should fail')
    failures += 1
else:
    print('ok   unsupported profile pair rejected')

print(f'matrix failures: {failures}')
sys.exit(1 if failures else 0)
