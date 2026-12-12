# Conversion matrix

Golden tests for source → target pairs belong here. Each pair should have:

- a small source fixture,
- the expected target output,
- a `report.json` with mapped/unsupported/lossy counts,
- a test that runs the profile-selected converter.

No game data is included. Pairs are added as profiles are implemented, not as
N×N hand-written converters.
