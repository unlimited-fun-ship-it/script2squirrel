# Format profiles

Each JSON file describes one source/target format. The converter should be
driven by these profiles rather than by pairwise converters.

Fields:

| Field | Meaning |
|---|---|
| `id` | Stable profile id used by the CLI and tests |
| `label` | Human-readable name |
| `family` | `text-script` or `squirrel` |
| `version` | Game/format version this profile targets |
| `parse` | A parser for this format exists |
| `emit` | An emitter for this format exists |
| `status` | `implemented`, `partial`, or `planned` |
| `requires_data` | Data files needed for data-aware conversions |
| `notes` | Current limitations |

## Implemented today

`rtw-text` is the current parser and `rex-squirrel` is the current emitter.
`rr-text` and `rex-text` are planned; `rex-squirrel` output uses the
`campaign_script_compat.nut` host shim.

The profiles are intentionally metadata-only for now. The next implementation
step is to make the parser/emitter select them, then add the shared IR and the
data-aware RR → REX conversions.
