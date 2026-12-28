# Native Jolt physics integration (experimental)

The external library complements the C++ institutional simulation. The
existing WebAssembly Jolt training yard remains unchanged; it is not the
authoritative city simulation.

## Build

The regular build has no external C++ library and uses a continuous swept
oriented-box reference. Enable the native library explicitly:

```bash
cmake -S . -B build-native -DMETRO_NATIVE_JOLT=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build-native --config Release --parallel 4
ctest --test-dir build-native -C Release -R 'world\.(clearance|obstructions|breakdown)|unreal.bridge' --output-on-failure
```

The build pins Jolt 5.3.0 (MIT) to its immutable Git commit. If the source is
already available locally, pass
`-DFETCHCONTENT_SOURCE_DIR_JOLT=/path/to/JoltPhysics` (the checkout must match
the pin). The default is offline-compatible and the pinned native option does
not require NVIDIA hardware. The optional baseline CPU configuration does not
limit simulation entity counts.

## Live use

Run the command centre with the chosen binary:
```bash
python Tools/command_centre/server.py --binary build-native/metrosim
```

Open the traffic overlay and click the middle of a road. The clearance
inspection shows each direction's stationary ground-vehicle contacts and the
distance travelled by a sedan-sized footprint before first contact. The JSON
endpoint is the existing `/api/detail?kind=road_clearance&id=0` (replace the
edge ID). The line protocol accepts
`{"op":"detail","kind":"road_clearance","id":0}`.

The independent `world.clearance` test includes large-coordinate rotated
boxes, actual persistent vehicle IDs, a car across both lanes, self-exclusion,
the API, a save/reload and a city snapshot. On a native build the test must
report `jolt-native-5.3.0`; a fallback is not accepted.

## Validation

The targeted CI run at commit `cfef64d3aa54799669cf94cd88d05c3507454c2c`
passed on both Ubuntu and Windows:
[run 51962272896](https://github.com/Tophacks/Metropolitan-Security-Simulator/actions/runs/51962272896).
Each runner reported the native backend, 479 clearance checks, 17,784
obstruction checks, 27 breakdown checks and a passing engine-free bridge.
The first Windows run had a static/dynamic MSVC runtime mismatch; the fix
inherits the project runtime. This does not establish a full Windows desktop
release, GPU performance or full regression readiness.

## Scope and next stage

The new query is not a rigid-body response solver. Both backends inspect
stationary unparked land vehicles, model their bodies as upright boxes and
sweep a straight section without steering or rotating. They ignore parking
spaces, moving obstacles, elevation, pedestrians, turn connectors and surface
dynamics. Distances are measured from the road interior entry; a footprint
already overlapping returns zero. The reference and Jolt may differ at very
near-grazing float-precision boundaries. A read-only inspection must not alter the
simulation hash or save file. The same geometry is now used to derive the
stationary-lane obstruction index, meaning a stopped vehicle across two lanes
can affect both directions. The original per-contact travel-delay rule remains
in force, not a physical stop or collision response. Schema 9 is unchanged:
historical routes and replay results may differ from the previous implementation
and cross-backend equality at grazing contacts is not promised.

Next: add a tested, event-driven braking/hold/release mechanism with persistent
collision events; consume physical contact results in the authoritative
simulation only after deterministic cross-platform tests, recovery rules and
institutional regressions pass. Do not merge the current budget-regression
branch or substitute the collision forecast for full-world physics.
