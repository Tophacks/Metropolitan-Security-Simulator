# Town12 source audit (not an imported game map)

The public source branch `assets/town12-source` remains separate from the playable
alpha. The three Town12 roots contain placements and map-local files, not
necessarily all referenced geometry, materials, textures, or blueprints.
Use `audit/town12` to audit the source without merging bulky native files.

The workflow checks the exact uploaded binary payloads
against the pinned upstream Git LFS SHA-256 pointers, verifies package headers,
searches literal ASCII/UTF-16 package names, and inventories missing candidate
dependencies including their original bytes and SHA-256. It fetches only upstream
Git metadata, not additional LFS payloads. Reports record the source commit.
A matching native Asset Registry is still required to discover all hard/soft
dependencies and mount paths; literal hits are not a recursive closure and can
include non-dependency strings. A separate, bounded temporary acquisition job may retrieve those candidates for
recursive survey (2 GB maximum and three waves per run). Only checksums and
reports are uploaded; raw payloads remain in temporary job storage. This is
an acquisition budget, not a player hardware limit. License review is not complete. Any mismatched original
bytes, including line-ending normalization, are reported rather than waived.

The OpenDRIVE check is independent. The locally verified upstream file
(`f98c73781417021cd0e9821bad3fecd69a192b837ade0b9aed12be3cfe69d32e`,
71,359,825 bytes) has 7,056 roads, 628 junctions, 28,615 line/arc segments,
329,872.947 m of summed road reference lengths, 5,953 junction connections,
14,112 road link records, and no dangling references at the checked road/junction
level. Road reference validation is not lane-level routing or physics alignment.

Run the same audit independently with an upstream metadata checkout:

```sh
python Tools/assets/town12_audit.py --source /path/to/AssetSources/CARLA \
  --upstream /path/to/upstream-metadata --source-commit <asset-commit> \
  --output town12-audit.json
```

The game still uses Greater Harrowgate. Do not load native Unreal packages in
the browser or label the source checkpoint a runtime pack. The next gates are
complete Asset Registry closure, per-dependency license review, editor import,
portable spatial export, world-coordinate and lane-level graph conversion,
and measured integration into the existing simulation.
