# script2squirrel — campaign text script → Squirrel converter

[![tests](https://github.com/unlimited-fun-ship-it/script2squirrel/actions/workflows/tests.yml/badge.svg)](https://github.com/unlimited-fun-ship-it/script2squirrel/actions/workflows/tests.yml)

Standalone tool (no REX/M2EX source dependency): converts a classic Total War
`campaign_script.txt` into a Squirrel module, preserving the script's structure
(monitors, conditions, if/while blocks, counters, commands) and routing engine
access through one small compatibility table.

**Status:** early prototype. The parser covers the classic RTW campaign-script grammar and
has been run against real vanilla and mod campaign scripts without parse failures; the
Squirrel host binding (`campaign_script_compat.nut`) is a documented shim, so unmapped
commands/conditions are reported and kept as calls rather than silently dropped.

Related projects:
- [rex-squirrel-guide](https://github.com/unlimited-fun-ship-it/rex-squirrel-guide) — Squirrel/Quirrel scripting guide for the REX community patch.
- [squirrel-api-documentation](https://github.com/unlimited-fun-ship-it/squirrel-api-documentation) — Squirrel/Quirrel API documentation parser.

## Why

Classic Total War scripts are a bespoke text language (`monitor_event`, `if`, counters,
commands). Newer engine builds (and REX community work) expose a Squirrel/Quirrel runtime.
This tool lets an existing campaign script move to that runtime in one pass: structure is
kept exactly, engine access goes through one compat table, and every unmapped item is
listed in the conversion report so the port can be finished incrementally instead of
rewriting the whole script by hand.

## Usage

```sh
python3 script2squirrel.py campaign_script.txt campaign_script.nut --report conversion.json
```

Copy `campaign_script_compat.nut` next to the generated script (or make it
importable by the host). The generated module starts with:

```squirrel
local CS = import("campaign_script_compat.nut");
```

## What is preserved

- `script` / `end_script`, comments (input comments are dropped; the report
  records line numbers instead)
- `monitor_event <Event>` and `monitor_conditions` → `CS.onEvent` / `CS.onConditions`
- condition lines (`and` / `or` / `not`), including `I_CompareCounter`,
  `FactionType`, `Trait` mappings; anything else becomes
  `CS.unsupportedCondition(ctx, "...")` and is listed in the report
- `if` / `if_not` / `while` blocks → Squirrel `if` / `while`
- counters (`declare_counter`, `inc_counter`, `set_counter`) → compat counter store
- `console_command`, `historic_event`, and braced block commands
  (`spawn_army { ... }` etc.) → `CS.commandBlock(...)`; unknown commands →
  `CS.command("...")` and are listed in the report
- `terminate_monitor`, `terminate_script`, `wait_monitors`

## Philosophy

The converter is deliberately **lossless in structure, explicit about missing
semantics**: no command or condition is silently deleted. Unmapped items are
kept as calls through the compat layer and reported, so a port can be
incremental (implement helpers in `campaign_script_compat.nut` over time).

## Conversion report

```sh
python3 script2squirrel.py campaign_script.txt campaign_script.nut --report conversion.json
```

`conversion.json` lists every unmapped condition/command with its source line, plus
monitor/output counts, so nothing is hidden.

## Tests

```sh
python3 tests/run_tests.py
```

CI runs the same command on push/PR. The tests convert sample scripts and check the emitted
API calls, delimiter balance, report contents and module return value (no Squirrel
interpreter needed).

## AI disclosure

This project is AI-generated (assembled by an AI agent, DeepSeek) and has not been
reviewed by a human. Use it as a starting point and review the generated scripts.
