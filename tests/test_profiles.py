#!/usr/bin/env python3
"""Validate the format-profile metadata."""
import json
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
PROFILES = sorted((ROOT / 'profiles').glob('*.json'))
REQUIRED = {'id', 'label', 'family', 'version', 'parse', 'emit', 'status', 'requires_data', 'notes'}
STATUSES = {'implemented', 'partial', 'planned'}

failures = 0
seen = set()
for path in PROFILES:
    try:
        data = json.loads(path.read_text(encoding='utf-8'))
    except Exception as exc:
        print(f'FAIL {path.name}: {exc}')
        failures += 1
        continue
    missing = REQUIRED - set(data)
    if missing:
        print(f'FAIL {path.name}: missing {sorted(missing)}')
        failures += 1
        continue
    if data['id'] in seen:
        print(f'FAIL {path.name}: duplicate id {data["id"]}')
        failures += 1
    seen.add(data['id'])
    if data['status'] not in STATUSES:
        print(f'FAIL {path.name}: bad status {data["status"]}')
        failures += 1
    for key in ('parse', 'emit'):
        if not isinstance(data[key], bool):
            print(f'FAIL {path.name}: {key} is not boolean')
            failures += 1
    if not isinstance(data['requires_data'], list):
        print(f'FAIL {path.name}: requires_data is not a list')
        failures += 1
    print(f'ok   {data["id"]}: parse={data["parse"]} emit={data["emit"]} status={data["status"]}')

required_ids = {'rtw-text', 'rex-squirrel', 'rr-text', 'm2tw-text', 'lua', 'm2ex-squirrel'}
missing = required_ids - seen
if missing:
    print(f'FAIL missing profiles: {sorted(missing)}')
    failures += 1

print(f'profiles: {len(PROFILES)}, failures: {failures}')
sys.exit(1 if failures else 0)
