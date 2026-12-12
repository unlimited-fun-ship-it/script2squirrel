# edb_hidden_resources

Small standalone C++17 utility for the RR → REX scripting gap.

- Reads the `hidden_resources` declaration from an
  `export_descr_buildings.txt`.
- Lists those resource names.
- Optionally rewrites a campaign script so that:

  ```text
  HasResource <hidden_resource>
  ```

  becomes

  ```text
  HasHiddenResource <hidden_resource>
  ```

  This is needed because Rome Remastered's `HasResource` accepts hidden
  resources, while REX has a separate `HasHiddenResource` condition.
  `HasResource` for trade resources is left unchanged.

It is a preprocessing utility; it does **not** convert a full RR campaign
script to Squirrel. Run the rewritten script through the RR → REX/Squirrel
pipeline afterward.

## Build

```sh
make
```

## Usage

List hidden resources:

```sh
./edb_hidden_resources --edb /path/to/data/export_descr_buildings.txt --list
```

Rewrite a script to a file:

```sh
./edb_hidden_resources \
  --edb /path/to/data/export_descr_buildings.txt \
  --script /path/to/campaign_script.txt \
  --output campaign_script.rex.txt
```

Write the rewritten script to stdout:

```sh
./edb_hidden_resources --edb ... --script ... > campaign_script.rex.txt
```

`--quiet` suppresses the `hidden resources: N; HasResource rewrites: M`
summary on stderr.

## Behaviour

- The EDB parser looks for lines whose first token is `hidden_resources`;
  comments after `;` are ignored.
- Multiple `hidden_resources` lines are merged.
- Matching is case-insensitive for both resource names and the `HasResource`
  token.
- Comments and quoted strings in the script are not modified.
- Line endings are preserved.
- Resource names not present in the EDB list are left as `HasResource`.

This utility only handles `hidden_resources`; it does not validate the rest of
the EDB and does not know whether a resource is a trade resource. That is
exactly why the EDB list is required.

## Tests

```sh
make test
```

The fixture is synthetic; no game files are included.

## Limits

- One utility, one job: it maps `HasResource` to `HasHiddenResource`, not every
  RR/REX condition difference.
- The EDB must contain the usual global `hidden_resources` line; a missing line
  produces a warning and no rewrites.
- Some RR mods (e.g. RIS) instead declare hidden resources in
  `descr_sm_resources.txt` with `"subtype": "hidden"`. This tool intentionally
  reads only the EDB declaration requested; a separate resource-file reader
  would be needed for that layout.
- Native plugins/scripts built around this should be single-player only.
