#!/usr/bin/env python3
"""Native C++ profile matrix tests (golden outputs shared with the Python matrix)."""
import json
import os
import pathlib
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
MATRIX = ROOT / 'tests' / 'matrix'
CXX = os.environ.get('CXX', 'g++')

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
    binary = tmp_path / 'totalwar-script-converter'
    build = subprocess.run([CXX, '-O2', '-std=c++17', str(ROOT / 'cpp' / 'totalwar_script_converter.cpp'),
                            '-o', str(binary)], capture_output=True, text=True)
    if build.returncode != 0:
        print('FAIL native build:', build.stderr[-2000:])
        sys.exit(1)
    print('ok   native build')
    for name, source, target, extra, expected_name in CASES:
        case = MATRIX / name
        out = tmp_path / (name + ('_out.nut' if expected_name.endswith('.nut') else '_out.txt'))
        command = [str(binary), '--from', source, '--to', target,
                   str(case / 'source.txt'), str(out)]
        for index in range(0, len(extra), 2):
            value = extra[index]
            if value == '--edb':
                command[1:1] = [value, str(case / extra[index + 1])]
            else:
                command[1:1] = [value, str(case / extra[index + 1])]
        result = subprocess.run(command, capture_output=True, text=True)
        if result.returncode != 0:
            print(f'FAIL {name}: exit {result.returncode}: {result.stderr.strip()}')
            failures += 1
            continue
        expected = (case / expected_name).read_text(encoding='utf-8')
        actual = out.read_text(encoding='utf-8')
        if actual != expected:
            print(f'FAIL {name}: native output differs from {expected_name}')
            failures += 1
        else:
            print(f'ok   {name}: native {source} -> {target}')

    # Every supported source -> every supported text/Squirrel target.
    for source in ('rtw-text', 'rex-text', 'rr-text', 'm2tw-text'):
        for target in ('rtw-text', 'rex-text', 'rr-text', 'm2tw-text', 'lua', 'rex-squirrel', 'm2ex-squirrel'):
            out = tmp_path / f'all_{source}_to_{target}.out'
            r = subprocess.run([str(binary), '--from', source, '--to', target,
                                str(MATRIX / 'rtw_to_rex_text' / 'source.txt'), str(out)],
                               capture_output=True, text=True)
            if r.returncode != 0 or not out.is_file() or out.stat().st_size == 0:
                print(f'FAIL native all-pairs {source} -> {target}: {r.stderr.strip()}')
                failures += 1
    print('ok   native all supported profile pairs')

    listing = subprocess.run([str(binary), '--list-profiles'], capture_output=True, text=True)
    if listing.returncode != 0 or 'rtw-text' not in listing.stdout or 'rex-squirrel' not in listing.stdout:
        print('FAIL native --list-profiles')
        failures += 1
    else:
        native_profiles = {}
        for line in listing.stdout.splitlines()[1:]:
            fields = line.split('\t')
            if len(fields) >= 4:
                native_profiles[fields[0]] = (fields[2] == 'true', fields[3] == 'true')
        declared = {}
        for path in sorted((ROOT / 'profiles').glob('*.json')):
            data = json.loads(path.read_text(encoding='utf-8'))
            declared[data['id']] = (bool(data['parse']), bool(data['emit']))
        if native_profiles != declared:
            print('FAIL native profile table does not match profiles/*.json')
            failures += 1
        else:
            print('ok   native --list-profiles (matches profiles/*.json)')

print(f'native matrix failures: {failures}')
sys.exit(1 if failures else 0)
