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

- `rtw-text`: parser + text emitter.
- `rex-text`: parser + text emitter (classic token set; extensions still partial).
- `rr-text`: parser + text emitter with RR condition heads.
- `m2tw-text`: parser + text emitter for Medieval II campaign text.
- `rex-squirrel`: Squirrel emitter through `campaign_script_compat.nut`.
- `m2ex-squirrel`: M2EX Squirrel emitter through the same compatibility table.
- `lua`: generic Lua emitter through `campaign_script_compat.lua`.
- data-aware RR → REX/Lua hidden-resource mapping when EDB /
  `descr_sm_resources.txt` is supplied.

All supported pairs are exercised by `tests/test_matrix.py` (Python reference)
and `tests/test_native_matrix.py` (native C++ CLI). The native profile table is
validated against these JSON files. GUI profile selection is still pending.
