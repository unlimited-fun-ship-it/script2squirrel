# Architecture

The converter is being organised as **one canonical intermediate
representation (IR), many format profiles**, not as one converter for every
source/target pair.

## Pipeline

```text
source text
  -> profile parser
  -> canonical IR
  -> profile translator + data context
  -> target emitter
```

The IR represents modules, includes, monitors/events, condition trees,
commands, control flow, counters/labels and source spans. Format profiles map
canonical token ids to their own token names and parameter rules.

## Repository layout

```text
profiles/              format metadata (see profiles/README.md)
docs/                  architecture and format notes
cpp/                   native CLI + GUI (current implementation)
totalwar_script_converter.py  Python reference CLI
tests/                 structural tests and conversion fixtures
tools/edb_hidden_resources/   RR hidden-resource data-context utility
```

Planned additions:

```text
src/ir/                shared IR (C++ primary implementation)
profiles/*.json        one profile per format/version
tests/matrix/          source -> target coverage matrix
```

## Current status

- Shared IR extracted to `twscript_ir.py`; parser and emitters operate on it.
- Profiles are loaded from `profiles/*.json` and select the parser condition
  heads and target emitter.
- `rtw-text`, `rex-text`, `rr-text`, `m2tw-text` are parseable; text targets emit
  normalized text; `rex-squirrel` and `m2ex-squirrel` emit Squirrel; `lua`
  emits a generic Lua module.
- The RR parser reuses the classic grammar with profile-specific condition
  heads; RR-specific command/event semantics are still partial.
- Data-aware RR → REX/Lua hidden-resource mapping works with EDB and
  `descr_sm_resources.txt` data.
- Both the Python reference and native C++ CLI implement profile selection,
  text emission, hidden-resource mapping and the supported profile matrix.
- The native profile table is checked against `profiles/*.json` by
  `tests/test_native_matrix.py`.
- `tests/test_matrix.py` covers the Python reference; `tests/test_native_matrix.py`
  covers the native CLI against the same golden outputs, including Lua and
  M2TW/M2EX profiles.
- `tools/edb_hidden_resources` remains the standalone C++ data tool.
- GUI still uses the classic conversion path; profile selection is CLI-first.

## Conversion policy

Do not create N×N pairwise converters. Add:

1. a parser for the source profile,
2. profile metadata and token mappings,
3. data-context providers where parameters depend on data files,
4. an emitter that consumes the IR.

Every conversion must report unmapped and lossy items. "Any to any" means
best-effort with explicit diagnostics, not lossless translation.

## Migration order

1. Profiles and repository layout — done.
2. Extract the existing parser AST into the shared IR — done.
3. Add profile-selected parsers/emitters — done for text + Squirrel.
4. Add RR text parsing and RR → REX/Squirrel conversion — partial.
5. Add REX text and remaining profiles — partial; BI/Alexander planned.
6. Add the golden conversion matrix and capability report — Python and native
   CLI matrices are in place; GUI profile UI is pending.
