# Local integrated workspace

Open this folder in Cursor. The checked-out local branch is `integration`.

## Included

- Alpha first week and governance interface from `codex/alpha-first-week`
- Traffic, odometer, obstruction, native Jolt and braking-forecast work from `codex/native-jolt-braking-forecast`
- Character geometry and asset work from `character-realism`
- Earlier feature branches already contained in the desktop/alpha or native history

The repository was reconstructed from GitHub source snapshots. Local Git
commits and ancestry are synthetic, preserving the source snapshots and merge
results. The original remote Git history is not included. No remote branch was
modified. The local `snapshot/alpha`, `snapshot/native`,
`snapshot/characters` and `snapshot/desktop` branches preserve the source
snapshots for comparison.

Character registry and browser animation clips were regenerated after merging.
The default build uses the portable physics backend. Native Jolt is optional
and needs access to the pinned upstream source, as described in
`Documentation/NATIVE_PHYSICS.md`.

## Build and run

Install CMake 3.20+, a C++20 compiler and Python 3.11+. From this folder:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel 4
ctest --test-dir build -C Release --output-on-failure
python Tools/command_centre/server.py --region --seed 9
```

Open http://127.0.0.1:8710. On Windows use the same commands in PowerShell with
Visual Studio's C++ build tools installed. The server detects the executable
under `build/Release` or `build`.

For detailed character assets, install the requirements described in
`README.md` and run the CityAssets build. Blender is required for the full
model export.

## Current integration candidate

The regional alpha interface and acceptance tests, ministerial authority checks,
appointment-board scheduling and financial-accounting corrections are now
integrated. The old annual unrestricted-balance regression passed its unchanged
69-check test after the correction. See
[Documentation/ALPHA.md](Documentation/ALPHA.md) for current scope, launch
instructions, and release gates. Earlier native and Windows test results are
historical, not proof of the exact current tree.
