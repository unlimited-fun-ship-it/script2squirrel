# edb_hidden_resources

Small standalone C++17 utility for the RR → REX scripting gap.

It reads RR hidden resources from either or both of:

- the classic `hidden_resources` line in `export_descr_buildings.txt`
- `descr_sm_resources.txt` entries with `"subtype": "hidden"` (used by RIS 0.7)

It can list them, and optionally rewrite a campaign script so that:

```text
HasResource <hidden_resource>
```

becomes

```text
HasHiddenResource <hidden_resource>
```

Rome Remastered's `HasResource` accepts hidden resources; REX has a separate
`HasHiddenResource` condition. `HasResource` for ordinary trade resources is
left unchanged.

This is a preprocessing utility; it does **not** convert a full RR campaign
script to Squirrel. Run the rewritten script through the RR → REX/Squirrel
pipeline afterward.

## Build

```sh
make
```

## Usage

List hidden resources from an EDB:

```sh
./edb_hidden_resources --edb /path/to/data/export_descr_buildings.txt --list
```

List hidden resources from a Remastered resource file:

```sh
./edb_hidden_resources --resources /path/to/data/descr_sm_resources.txt --list
```

Both sources are merged if both are given:

```sh
./edb_hidden_resources \
  --edb /path/to/data/export_descr_buildings.txt \
  --resources /path/to/data/descr_sm_resources.txt \
  --script /path/to/campaign_script.txt \
  --output campaign_script.rex.txt
```

With `--script` and no `--output`, the rewritten script goes to stdout. A
summary goes to stderr unless `--quiet` is used.

## Behaviour

- The EDB parser looks for lines whose first token is `hidden_resources`;
  comments after `;` are ignored.
- The `descr_sm_resources.txt` parser finds resource objects whose
  `"subtype"` is `"hidden"`; comments and quoted strings are handled.
- Multiple sources are merged in order, case-insensitively.
- Matching is case-insensitive for resource names and `HasResource`.
- Comments and quoted strings in the script are not modified.
- Line endings are preserved.
- Resource names not in the hidden set are left as `HasResource`.

This utility does not validate the rest of the EDB or resource file, and it
does not know which resources are trade resources. That is exactly why the
hidden-resource declarations are required.

## Tests

```sh
make test
```

The fixtures are synthetic; no game files are included.

## Limits

- One utility, one job: it maps `HasResource` to `HasHiddenResource`, not every
  RR/REX condition difference.
- A missing declaration produces a warning and no matching rewrites from that
  source.
- Native plugins/scripts built around this should be single-player only.
