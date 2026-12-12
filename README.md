# Total War Script Converter — campaign text script → Squirrel converter

> **Repository rename:** this project is now
> [`totalwar-script-converter`](https://github.com/unlimited-fun-ship-it/totalwar-script-converter).
> The canonical CLI/binary names are now `totalwar-script-converter` /
> `totalwar_script_converter.py`. The old `script2squirrel` entry points and
> binary names remain as compatibility aliases for this transition release.

[![tests](https://github.com/unlimited-fun-ship-it/totalwar-script-converter/actions/workflows/tests.yml/badge.svg)](https://github.com/unlimited-fun-ship-it/totalwar-script-converter/actions/workflows/tests.yml)

Standalone tool (no REX/M2EX source dependency): converts a classic Total War
`campaign_script.txt` into a Squirrel module, preserving the script's structure
(monitors, conditions, if/while blocks, counters, commands) and routing engine
access through one small compatibility table.

**Implementations of the same converter:**
- **native binaries** (C++23, statically linked; recommended for end users) — CLI and a
  **native GUI** for Windows and Linux, all from
  [Releases](https://github.com/unlimited-fun-ship-it/totalwar-script-converter/releases); no Python,
  runtime, GUI toolkit or other install needed.
- a Python reference implementation (`totalwar_script_converter.py`), used by the test suite and
  parity checks. All produce identical output and reports.

**Status:** early prototype. The parser covers the classic RTW campaign-script grammar
(including `for_each`, `while_not`, `holding_while` and `include_script`) and has been run
against real vanilla and mod campaign scripts without parse failures; the Squirrel host
binding (`campaign_script_compat.nut`) is a documented shim, so unmapped commands/conditions
are reported and kept as calls rather than silently dropped. There is no real engine host
integration yet (see "Known limitations").

## Architecture and format profiles

The repository is moving toward one canonical IR with per-format profiles
rather than pairwise converters. See:

- [docs/architecture.md](docs/architecture.md)
- [profiles/README.md](profiles/README.md)
- [tests/matrix/README.md](tests/matrix/README.md)

Current status: both the Python reference and the native C++ CLI support
profile-driven `rtw-text`, `rex-text` and `rr-text` sources and text/Squirrel
targets. The GUI still uses the classic `rtw-text -> rex-squirrel` path. See
`docs/architecture.md` for the status.

### Profile CLI (Python reference)

```sh
python3 totalwar_script_converter.py --list-profiles
# rtw-text, rex-text, rr-text, m2tw-text
# -> text targets, rex-squirrel, m2ex-squirrel, lua

python3 totalwar_script_converter.py \
  --from rtw-text --to rex-squirrel \
  campaign_script.txt campaign_script.nut

python3 totalwar_script_converter.py \
  --from rr-text --to rex-text \
  --edb export_descr_buildings.txt \
  --resources descr_sm_resources.txt \
  campaign_script.txt campaign_script.rex.txt
```

Supported pairs are exercised by `tests/test_matrix.py` and
`tests/test_native_matrix.py`. Profiles now include `m2tw-text`, `m2ex-squirrel`
and a generic `lua` target using `campaign_script_compat.lua`. Data-aware
hidden-resource mapping is required for RR → REX/Lua; without EDB/resource data
the conversion reports the missing context. The native binary accepts the same `--from/--to/--edb/--resources`
options:

```sh
./cpp/totalwar-script-converter-linux-x86_64 \
  --from rr-text --to rex-text \
  --edb export_descr_buildings.txt \
  campaign_script.txt campaign_script.rex.txt
```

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

## Native GUI (bundled GUI library, no install)

The GUI is built from the **vendored Dear ImGui** sources (MIT, compiled into the executable)
with native platform backends — no GTK/Qt/.NET/Python/browser/runtime to install:

- **Windows:** `totalwar-script-converter-gui-windows-x86_64.exe` — real Win32 window (DirectX 11),
  native Open/Save dialogs, drag-and-drop a `campaign_script.txt` onto the window.
- **Linux (Linux Mint etc.):** `totalwar-script-converter-gui-linux-x86_64` — native X11/OpenGL window
  (the X11/OpenGL libraries are part of every desktop install), built-in file chooser,
  no extra packages.

![Linux GUI](docs/gui-linux.png)

![Windows GUI](docs/gui-windows.png)

GUI features: input/output browse (or native path fields), `// file:line` comments option,
strict flag, **Optimize output** option, Convert, Save report, Open output folder, conversion
stats (including optimization counters) and the unmapped-item list. The GUI uses the same
conversion core as the CLI (identical output).

```sh
# Linux: run the GUI (no arguments)
chmod +x totalwar-script-converter-gui-linux-x86_64
./totalwar-script-converter-gui-linux-x86_64

# optional CLI-style prefill / auto-convert:
./totalwar-script-converter-gui-linux-x86_64 campaign_script.txt out.nut --auto
```
```bat
:: Windows
totalwar-script-converter-gui-windows-x86_64.exe
```

The GUI library is bundled: `cpp/imgui/` (Dear ImGui, MIT; see `cpp/imgui/LICENSE.txt`).
Build both GUIs with `./cpp/build.sh` (Linux needs `libx11-dev libgl1-mesa-dev`; the Windows
GUI uses MinGW and OS DirectX DLLs only).

## Quick start (no dependencies)

Download the standalone binary for your OS from
[Releases](https://github.com/unlimited-fun-ship-it/totalwar-script-converter/releases):

- Windows: `totalwar-script-converter-windows-x86_64.exe`
- Linux: `totalwar-script-converter-linux-x86_64` (statically linked; chmod +x it)

The legacy `script2squirrel` names are also shipped as aliases for this
transition release.

```bat
:: Windows
totalwar-script-converter-windows-x86_64.exe campaign_script.txt campaign_script.nut --report conversion.json
```
```sh
# Linux
./totalwar-script-converter-linux-x86_64 campaign_script.txt campaign_script.nut --report conversion.json
```

No Python, runtime, DLLs or other dependencies are required. The binaries are statically
linked single files.

### CLI

```sh
totalwar-script-converter campaign_script.txt campaign_script.nut --report conversion.json
totalwar-script-converter campaign_script.txt --check             # parse + coverage stats only
totalwar-script-converter campaign_script.txt out.nut --strict    # exit 2 if anything is unmapped
totalwar-script-converter campaign_script.txt out.nut --source-lines  # // file:line comments
totalwar-script-converter campaign_script.txt out.nut --optimize    # optional safe optimization pass
totalwar-script-converter campaign_script.txt out.nut --aggressive  # aggressive (implies --optimize)
totalwar-script-converter campaign_script.txt out.nut --suggest-factoring  # detect parameterizable monitors
totalwar-script-converter campaign_script.txt out.nut --factor-helpers      # emit helper functions + calls
totalwar-script-converter --check-updates                             # check GitHub for a newer release
totalwar-script-converter --version
```

(The Python reference works the same way: `python3 totalwar_script_converter.py ...`.)

### Performance

Measured on a generated 56,000-line (1.9 MB) campaign script:

| implementation | time |
|---|---|
| Python reference | ~0.36 s |
| native C++ binary | ~0.10 s |

The Python tool is already fast enough for any real campaign script; the native binary is
mainly for zero-dependency distribution and is roughly 3–4× faster.

Memory-conscious for very large mod scripts (streamed output, shared per-file line storage).
Measured on generated files: 1,000,006 lines (30.7 MB) in ~1.4 s / 434 MB RSS; 3,000,004
lines (92 MB) in ~4.1 s / 1.29 GB RSS. Python handles 1M lines in ~6.4 s / 604 MB.

### Build the native binary yourself

```sh
./cpp/build.sh        # Linux binary (+ Windows .exe if mingw-w64 is installed)
```

Requirements: a C++23 compiler (`g++`); optional `x86_64-w64-mingw32-g++` for the Windows
build. The binary is statically linked and depends only on the OS.

### Python reference

```sh
python3 totalwar_script_converter.py campaign_script.txt campaign_script.nut --report conversion.json
```

Copy `campaign_script_compat.nut` next to the generated script (or make it
importable by the host). The generated module starts with:

```squirrel
local CS = import("campaign_script_compat.nut");
```

## Optional optimization pass (`--optimize` / `--aggressive`, GUI checkboxes)

Off by default. Two levels:

### Safe level — `--optimize` (GUI: "Optimize output")

- **dead statements removed** — anything directly after `terminate_monitor`,
  `terminate_script`, `return` or `break` in the same block can never execute;
- **empty monitors removed** — a monitor whose body is empty has no observable effect;
- **constant `if`/`if_not` blocks inlined/dropped** — an `if` with no conditions is always true
  (its body is inlined); an `if_not` with no conditions is always false (dropped);
- **redundant trailing `return` removed** from monitor bodies.

### Aggressive level — `--aggressive` (GUI: "Aggressive …", implies the safe level)

- **unused counters dropped** — a `declare_counter` is removed when its name is not referenced
  anywhere else in the converted script (conditions, commands, braced blocks, headers);
- **duplicate monitors merged** — monitors in the same parent block with an identical event and
  identical conditions are merged into one monitor whose bodies run in original order. This is
  skipped if any body contains `terminate_monitor`/`terminate_script`/`return`/`break`/
  `goto`/`set_label` (or a nested monitor), because merging would change those semantics.

> **Aggressive is opt-in for a reason:** dropping unused counter declarations changes the
> engine's counter registry (host/other-script readers), and merging monitors changes their
> ordering relative to other monitors that fire on the same event. Only use it when you know
> the script owns those counters and monitor order is not observable.

The report gains an `"optimizations"` block with `dead_statements`, `empty_monitors`,
`constant_ifs`, `trailing_returns`, `unused_counters` and `merged_monitors` counters. All
optimization is an AST pass: no command reordering beyond the documented monitor merge, and
safe level never changes counters.

## Monitor factory suggestions (`--suggest-factoring`, GUI: "Suggest monitor factories")

Analysis-only pass (it does **not** modify the generated Squirrel yet). It finds groups of
monitors in the same scope that have the same event header and command/condition structure and
differ only in identifier/number atoms — i.e. the difference could be lifted into a Squirrel
helper function. Co-varying slots (e.g. the same faction appearing in a condition and in a
`console_command`) are merged into a single parameter.

Example output:

```
factoring: 1 candidate group(s); 3 monitors
  group 1: FactionTurnStart, 3 monitors (lines 2, 6, 10), 1 parameter(s)
    p0 = romans_julii, romans_scipii, macedon
    template:
      monitor_event FactionTurnStart
      FactionType {p0}
      console_command "add_money {p0}, 1000"
```

The equivalent future Squirrel factoring would be a helper taking `p0`, instantiated once per
value. Limitations: plain-command monitor bodies only (no nested `if`/`while`/braced command
blocks in the body). The GUI shows the same report under "Monitor factory candidates".

## Emit monitor factories (`--factor-helpers`, GUI: "Emit monitor factories")

Turns the detected structure into actual Squirrel helper functions. Factoring is done on the
**generated Squirrel code** (not hand-mapped source text), so it is mapping-safe: monitors are
grouped only when their emitted token skeleton (everything except string/number literals) is
identical, and only the differing literals become parameters. Every helper call is emitted at
the original monitor position, preserving registration order.

```
function __s2s_monitor_factory_0(p0, p1) {
    CS.onEvent("FactionTurnStart", function(ctx) {
        if (!((CS.factionType(ctx) == p0))) { return; }
        CS.consoleCommand(p1);
    });
}

__s2s_monitor_factory_0("romans_julii", "\"add_money romans_julii, 1000\"");
__s2s_monitor_factory_0("romans_scipii", "\"add_money romans_scipii, 1000\"");
```

Notes: parameters are whole literals (e.g. the full console-command string), which is robust but
less concise than hand-written atom parameters; the same event name is required (the event name
is never turned into a parameter); `--source-lines` comments inside factored helper bodies are
dropped (the call site keeps a comment-free call). The report gains
`"factored": {"helpers": N, "monitors": M}` and the CLI prints a `factored:` summary.

## What is preserved

- `script` / `end_script`, comments (input comments are dropped; the report
  records line numbers instead)
- `monitor_event <Event>` and `monitor_conditions` → `CS.onEvent` / `CS.onConditions`
- condition lines (`and` / `or` / `not`), including explicit mappings for
  `I_CompareCounter`, `FactionType`, `Trait`, `I_IsPlayerTurn`, `I_Treasury`,
  `I_SettlementOwner`, `SettlementBuildingExists`, `EventCounter`; anything else becomes
  `CS.condition(ctx, "...")` and is listed in the report
- `if` / `if_not` / `while` / `while_not` → Squirrel `if` / `while` (with negated condition)
- `holding_while` → `CS.holdingWhile(...)` (all iterations run immediately, with a 1,000,000 cap)
- `for_each` → `CS.forEach(iterator, scope, identifier, ...)` (host provides entity iteration)
- `include_script` → **inlined at conversion time**, paths relative to the including file;
  included files are listed in the report
- counters (`declare_counter`, `inc_counter`, `set_counter`) → compat counter store
- `console_command`, `historic_event`, explicit `set_faction_standing`,
  `kill_character`, `set_event_counter`, `give_trait`, and braced block commands
  (`spawn_army { ... }` etc.) → `CS.commandBlock(...)`; unknown commands →
  `CS.command("...")` and are listed in the report
- `terminate_monitor`, `terminate_script`, `wait_monitors`, `break`, `return`
- `goto` / `set_label` → `CS.goto(...)` / `CS.setLabel(...)` **shims only** (no faithful
  control-flow lowering yet) and listed in the report as `control-flow-goto`

## Philosophy

The converter is deliberately **lossless in structure, explicit about missing
semantics**: no command or condition is silently deleted. Unmapped items are
kept as calls through the compat layer and reported, so a port can be
incremental (implement helpers in `campaign_script_compat.nut` over time).

## Conversion report

```sh
python3 totalwar_script_converter.py campaign_script.txt campaign_script.nut --report conversion.json
python3 totalwar_script_converter.py campaign_script.txt --check          # parse + coverage stats only
python3 totalwar_script_converter.py campaign_script.txt out.nut --strict  # exit 2 if anything is unmapped
python3 totalwar_script_converter.py campaign_script.txt out.nut --source-lines  # // file:line comments
```

`conversion.json` lists every unmapped condition/command with its source line, plus
monitor/condition/command counts, optimization counters (when `--optimize` is used), inlined
`include_script` files and output counts, so nothing is hidden. `--strict` turns any unmapped
item into a non-zero exit code (2), and `--check` reports stats without writing output.

## Tests

```sh
python3 tests/run_tests.py
python3 tests/test_profiles.py
python3 tests/test_matrix.py
python3 tests/test_native_matrix.py
```

CI runs the same command on push/PR. The tests convert sample scripts and check the emitted
API calls, delimiter balance, report contents and module return value (no Squirrel
interpreter needed).

## Update check (`--check-updates`, GUI: "Check for updates")

Optional, on demand (no automatic network calls): queries the GitHub API for the latest release
in `unlimited-fun-ship-it/totalwar-script-converter` and compares it with the built-in version. On Windows
this uses WinHTTP; on Linux it uses `curl`/`wget` if available. The GUI has a "Check for updates"
button and shows the result in its status line. `--version` prints the current version.

## Known limitations

- No real engine host integration yet: `campaign_script_compat.nut` is a shim. Event
  registration, counters, `console_command`, `for_each`, `holding_while` and control flow
  must be implemented by the host (M2EX EOP / REX Squirrel API / a test harness).
- Only common conditions/commands are mapped explicitly; most pass through
  `CS.condition` / `CS.command` and are counted in the report. Mapping coverage is the
  next development area.
- `goto`/`set_label` have no faithful Squirrel lowering (Squirrel has no goto); they are
  emitted through shims and reported.
- The generated Squirrel is not syntax-validated by an interpreter in CI yet; tests are
  structural.
- 1,000,000-iteration cap on `holding_while`.

## AI disclosure

This project is AI-generated (assembled by an AI agent, DeepSeek) and has not been
reviewed by a human. Use it as a starting point and review the generated scripts.
