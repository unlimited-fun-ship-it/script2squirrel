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
- `rex-squirrel`: Squirrel emitter through `campaign_script_compat.nut`.
- data-aware RR → REX hidden-resource mapping when EDB /
  `descr_sm_resources.txt` is supplied.

All supported pairs are exercised by `tests/test_matrix.py`. Native C++/GUI
profile selection is still being ported; the Python reference is the current
multi-profile pipeline.
