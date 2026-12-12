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

- Existing `rtw-text -> rex-squirrel` conversion is implemented.
- `rex-squirrel` is the current emitter target through
  `campaign_script_compat.nut`.
- Format profiles are metadata only today; the parser/emitter are not yet
  profile-selected.
- The parser AST is the interim IR. It will be factored into the shared IR
  before RR/REX conversion work.
- `tools/edb_hidden_resources` already provides data-aware hidden-resource
  information for RR → REX conditions.

## Conversion policy

Do not create N×N pairwise converters. Add:

1. a parser for the source profile,
2. profile metadata and token mappings,
3. data-context providers where parameters depend on data files,
4. an emitter that consumes the IR.

Every conversion must report unmapped and lossy items. "Any to any" means
best-effort with explicit diagnostics, not lossless translation.

## Migration order

1. Profiles and repository layout (this step).
2. Extract the existing parser AST into the shared IR.
3. Add profile-selected parsers/emitters.
4. Add RR text parsing and RR → REX/Squirrel conversion.
5. Add REX text and remaining profiles.
6. Add the golden conversion matrix and capability report.
