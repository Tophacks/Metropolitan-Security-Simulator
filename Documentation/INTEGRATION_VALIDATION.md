# Integration validation — 27 December 2026

## Reproducible headless alpha

A portable GCC C++20 Release build was compiled locally. On Greater Harrowgate
(seed 9, 3,000 individual residents, 810 initial personnel, 420,000 represented
residents), one untouched simulated week produced 187 incidents (26.71/day):
38 traffic collisions, 54 property crimes, 11 violent crimes, 67 medical
emergencies, five fires, five peaceful demonstrations, two separate civil
disturbances, two missing-person calls, and three administrative/infrastructure
events. All five demonstrations concluded peacefully. The city retained 33
investigations and 19 damage records. These are fictional simulation outcomes,
not empirical city crime statistics.

The two time-advance strategies (daily steps versus one seven-day step) yielded
byte-identical complete saves. A separate HTTP playthrough exercised chief
appointment, budget and independent oversight, the two-hour personal attendance
calendar and restoration, forbidden minister commands, simultaneous saves,
pause and 76-day delegated appointment. Five standalone Python HTTP tests
passed; 47 JavaScript unit tests passed. The original annual four-seed
leadership benchmark passed all 69 checks, including the unchanged
unrestricted-balance gate. The original 30- and 90-day checks also passed.

The intentional accounting change affects world evolution. The golden hashes
in `Tests/simulation/reference_hashes.json` were regenerated for all 12
existing cases; the separate migration test expects the already-current
schema 9 rather than the obsolete version 4. No acceptance margins,
test cases, incident seeds or comparison criteria were removed.

## Scaling observations

Command:
```sh
build/metrosim bench --scenario Simulation/Data/metropolitan_region.json --seed 9 --civilians 3000 --days 7
```

Same scenario, seed, represented population, and 810 initial personnel.
Measurements are local wall time on a single logical CPU, portable backend,
with other test workloads active; they are not GPU or Windows FPS. Per-count
incident totals come from identical separate deterministic seven-day runs.

| Individual residents | Incidents | Events processed | Advance seconds | Events/s | Peak MiB | Save MiB |
|---:|---:|---:|---:|---:|---:|---:|
| 500 | 215 | 1,085,123 | 12.664 | 85,684 | 83.2 | 4.06 |
| 3,000 | 187 | 1,671,397 | 15.329 | 109,033 | 108.8 | 5.18 |
| 10,000 | 209 | 3,234,415 | 26.446 | 122,304 | 184.6 | 8.38 |

At constant individual sample size (3,000), scaling represented population
half/double produces the following natural event counts for the same seed.
A scenario copy changes only each district's represented resident count.

| Represented population | Seven-day incidents | Incidents/day |
|---:|---:|---:|
| 210,000 | 103 | 14.71 |
| 420,000 | 187 | 26.71 |
| 840,000 | 374 | 53.43 |

Sample population and represented population are intentionally different.
The former drives individually simulated activity and compute; the latter
influences incident hazard. Neither table is a statistical calibration or a
limit on user hardware. At very high hazard, the current per-hour Bernoulli
generator saturates; a calibrated Poisson process remains a future change.

## Release gate

Local Chromium wrapper had no browser binary, and no native Jolt dependency or
Windows toolchain was available in this workspace. No claim of browser,
native-backend, installer, or interactive performance on the exact current
source is made from the local tests. Those remain CI or hands-on release gates.
See the [integration pull request](https://github.com/Tophacks/Metropolitan-Security-Simulator/pull/7)
for current CI status. The separate browser-training demonstrations do not
establish authoritative physical collision response in the living city.

### Additional verified evidence

- The twelve reference hashes were recomputed in a second independent run and
  matched exactly. Local Python also passed draw-order, Unreal source/asset
  consistency, and historical v1 migration/continuation checks.
- The target-specific [native CI run 52064918782](https://github.com/Tophacks/Metropolitan-Security-Simulator/actions/runs/52064918782)
  succeeded on Ubuntu and Windows for the integrated gameplay commit
  `92ddca03f26b0a104ec7788a314b385e539cb933`. Each platform reported
  `jolt-native-5.3.0`, 487 clearance checks, 17,784 obstruction checks,
  115,116 traffic checks, 890,807 traffic-stress checks, 27 breakdown checks
  and the engine-free Unreal bridge (six groups, no failures). The subsequent
  changes to those sources are formatting only; the latest tree still
  requires the rerun. This is not an installed Windows game or full dynamic
  collision acceptance.
- The portable engine-free Unreal bridge passed locally. The initially
  unsuccessful local browser launch was a missing Chromium executable, not
  evidence that the UI succeeded or failed. The browser, Windows installer
  and full sanitizer gates remain unverified on the latest commit.
- Completed all 49 portable simulation/world/establishment groups, plus the
  engine-free bridge: **50/50 groups passed**. The 49 groups reported
  1,212,935 checks and zero failures. The six-city 900-day restructuring
  comparison retained its original conditions and passed 17,221 checks.
- An additional final-source targeted run of the natural week and personal
  board HTTP tests passed both tests. The 47 JavaScript tests and five initial
  HTTP tests passed; the full pytest suite and real browser playthrough still
  require CI.
