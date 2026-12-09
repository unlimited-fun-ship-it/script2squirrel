# script2squirrel — campaign text script → Squirrel converter

Standalone tool (no REX/M2EX source dependency): converts a classic Total War
`campaign_script.txt` into a Squirrel module, preserving the script's structure
(monitors, conditions, if/while blocks, counters, commands) and routing engine
access through one small compatibility table.

**Status:** local-only prototype, not pushed to GitHub yet.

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

## Tests

```sh
python3 tests/run_tests.py
```

The tests convert sample scripts and check the emitted API calls, delimiter
balance, report contents and module return value (no Squirrel interpreter
needed).
