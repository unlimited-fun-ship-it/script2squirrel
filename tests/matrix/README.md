# Conversion matrix

Golden tests for source → target pairs belong here. Each pair should have:

- a small source fixture,
- the expected target output,
- a `report.json` with mapped/unsupported/lossy counts,
- a test that runs the profile-selected converter.

No game data is included. Pairs are added as profiles are implemented, not as
N×N hand-written converters.

## Current cases

- `rr_to_rex_text`: hidden-resource condition rewrite
- `rex_to_rr_text`: reverse hidden-resource condition rewrite
- `rtw_to_rex_text`: text emitter / control-flow preservation
- `rr_to_squirrel`: RR condition through the Squirrel emitter
- `rtw_to_squirrel`: classic text -> Squirrel
- all supported profile pairs: `rtw-text`, `rex-text`, `rr-text` to each text
  target and `rex-squirrel`
