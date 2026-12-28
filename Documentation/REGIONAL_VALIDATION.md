# Regional v10 validation — 27 December 2026

This records actual results, not feature estimates. The source is the integration
branch; the changes preserve the authoritative C++ simulation and the original
district scenario. Windows installer and real GPU validation are release gates,
not assumed successes.

## Reproducible scenario

```sh
python Tools/command_centre/server.py --region --seed 9
build/metrosim run --scenario Simulation/Data/metropolitan_region.json --seed 9 --days 7
```

Six districts, fourteen agencies, 420,000 represented residents, 3,000 individual
civilian identities and 810 agency personnel. In the unattended first week:

| Measurement | Count |
|---|---:|
| All incidents | 240 |
| Property crimes | 60 |
| Financial-crime allegations | 10 |
| False alarms | 7 |
| Peaceful demonstrations (both ended peacefully) | 2 |
| Separate public disorder | 1 |
| Collisions | 50 |
| Collisions linked to actual moving cars | 26 |
| Identified injured drivers treated and admitted | 10 |
| Medical emergency calls | 69 |
| Fires | 14 |
| Investigations opened | 36 |
| Damage and repair records | 52 |
| Persistent criminal networks | 6 |
| Linked network incidents | 29 |
| Scoped agency assessments | 320 |
| C++ events processed | 1,672,967 |

A further 35 simulated days continued the same saved city. At day 42: 92
network-linked incidents, 48 reviewed associations, 21 supported findings, and
23 open property/financial inquiries. All six group influence values remained
within their defined bounds; network finding counts exactly matched the supported
case records. The vice-minister report contained 21 supported findings, without
disclosing the hidden membership.

The complete seven-day saves were byte-identical across daily skips and one
168-hour skip. The added fixture also checks that a reported instance of individual
disorder creates exactly one separate incident rather than turning a lawful
demonstration into an unlawful one. Both the natural week and fixture use the
actual C++ simulation.

## Local verification

- 49 existing C++ test groups were run. The regional organisation acceptance gate
  initially failed after the regional events changed. The model was corrected so
  an ethical and capable chief estimates candidate competence more reliably,
  and the original 294 assertions passed without changing seeds or thresholds.
  The four other regional-dependent groups were rerun successfully on that
  correction. The district legacy selection rules did not change.
- New regional persistence and disorder group: 286 checks, zero failures.
  Total across the 50 groups, using the final regional-dependent rerun counts: 1,212,976 checks, zero remaining failures.
- The separately compiled dependency-free Unreal bridge passed before the
  leadership-only correction. Unreal Editor itself was not run.
- Original 365-day financial test: 69 checks, zero failures, positive total-cash
  difference in all four seeds (344,042.86; 267,050.07; 269,272.67; 546,095.32).
  Mean 356,615.23. Unrestricted-balance acceptance thresholds were not changed.
- Five standalone HTTP playthroughs passed after the final leadership change,
  including permissions, daily/fast-forward persistence and delegation.
- All twelve whole-world reference hashes were regenerated for schema v10 and
  independently recomputed successfully.
- 47 JavaScript tests passed, including the physical layer.
- The opted-in developer adviser recorded twelve commands and replayed exactly;
  its endpoint is disabled by default and minister commands cannot advise officers.
- Asset registry validation passed for 145 assets at three LODs. All 30 clips
  supplied poses for all 30 finger bones at both test phases. Full asset pytest
  and GLB export require the CI dependencies; the local environment lacked pytest
  and Blender.
- Native Jolt v5.3.0 on both Windows and Ubuntu: seven tests each passed on
  commit `94403ffaedfece72857643fa23db11cb5d2f9c29` (workflow 52128266800).
  The native backend was explicitly identified by the clearance test. These
  results precede the last leadership/format/test-only follow-up; the final
  candidate needs its own exact-source run.

## Headless scaling

Three sequential runs per scale, three simulated days each, seed 9, the regional
scenario, portable GCC C++20 -O2, single simulation thread on a Linux Intel Xeon
Platinum 8573C host with nine visible logical CPUs. Results are medians, not GPU
or customer-laptop measurements.

| Individual civilians | Time for 3 days | Events/s | Peak MiB |
|---:|---:|---:|---:|
| 500 | 0.798 s | 583,702 | 81.1 |
| 3,000 | 1.128 s | 633,308 | 107.4 |
| 10,000 | 2.370 s | 581,498 | 181.8 |

Raw repetitions, save/load timings and run spreads:
[Benchmarks/results/regional-v10.json](../Benchmarks/results/regional-v10.json).

## Known limitations and release gates

The core is playable as a headless regional alpha. This is not proof of a
complete GTA-scale physics engine or commercial game. Road collisions link
statistical events to real moving vehicles and repair records but do not run a
continuous rigid-body contact solver. Treatment waits for responders, but the
transfer to the hospital is event-based. Institutional reports are partial
incident assessments; the vice-minister is a delegated report/board role.
Court procedures, full individual criminal economies, full interiors, smoke,
and robust physical crowd collision avoidance remain out of scope.

The final Windows installer is not yet verified; its CI workflow runs the
full cross-platform checks, builds the models, installs, exercises the city and
observer, and uninstalls. The observer test now measures frame intervals and
draw load. Its CI renderer is software, which is not RTX performance.
Use the GPU test described in [ALPHA.md](ALPHA.md) on an actual Windows
machine to measure the installed build. No minimum hardware lock-out or
artificial population cap was added in this work.

### Cross-platform odometer reproducibility

The integrated MSVC runner passed all 51 C++ groups but failed one of the twelve
whole-city reference hashes. A byte-level FNV-1a comparison against the locally
reproduced 25-day regional seed-1 save isolated vehicle 101's odometer: Linux
stored `36444.764313849104` m; a one-ULP change to `36444.76431384911` m
reproduced the reported Windows hash exactly. A local instrumented run identified
the final parking diagonal's CRT-dependent `std::hypot` rounding as the source.
The explicit bounded-coordinate segment-length calculation now serves both
track distance and position; axis-aligned segments return their exact length.

The fixed Linux run produces the original Windows hash `1321af383e259817`.
Comparing both complete JSON saves found exactly one differing leaf (the
odometer), approximately 7.28e-12 m. All eleven other reference hashes remained
unchanged. The whole-state comparison remains exact, with a single intentional
reference update; an exact binary64 parking-diagonal assertion was added to the
traffic test. No tolerance or platform-specific baseline was introduced.
Existing saves retain their schema and values on load, though an exact replay of
a pre-fix save may differ in the last bits of a path distance or odometer.

Local focused results: traffic 115,121 checks; persistence 6,823; breakdown 27;
clearance 486; obstructions 17,784; regional life 286; zero failures.
The full updated Windows CI run is required to confirm the integrated fix.
