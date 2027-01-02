# Benchmarks

```bash
python3 Benchmarks/run.py --name my-machine
```

Only measured results belong here. To add yours, commit the file it writes to `results/`.

## Simulation core

| Case | Per simulated day | Times real time | Events per second | Peak memory |
|---|---|---|---|---|
| Prototype, 500 civilians | 14 ms | 6,075,288 | 2,139,366 | 21 MiB |
| Prototype, 2000 civilians | 35 ms | 2,447,481 | 1,435,749 | 26 MiB |
| Prototype, 8000 civilians | 86 ms | 1,005,261 | 1,535,077 | 58 MiB |
| Region, 3000 civilians | 161 ms | 535,413 | 1,350,435 | 60 MiB |
| Region, 12000 civilians | 434 ms | 199,210 | 1,056,401 | 109 MiB |

This is a headless, single-threaded run: Intel Xeon at 2.1 GHz in a 4-core cloud container, median of 3. The highest game speed, 100×, needs 6,000 times real time.

**Town12**, 3,000 residents and 721 officers, seed 7, five days, median of 5 runs, in the same container. A profile that has more happening costs little more.

| | Seconds | Events | Millionths of a second per event, best run |
|---|---|---|---|
| Before the combat update | 6.31 | 2,191,996 | 2.83 |
| Realism | 7.96 | 2,506,186 | 2.54 |
| Action | 8.48 | 2,732,375 | 2.46 |
| High intensity | 7.42 | 2,749,130 | 2.65 |

The runs differed by up to a third (6.4 to 8.6 s for Realism), so the order of the three profiles means nothing. Counted instructions do not vary: the search for the parked vehicle at
a point was a third of all work in Town12. Gathering the vehicles around somebody once per step takes one simulated day from 12.04 to 9.31 thousand million instructions, with
the same city to the last byte. A day costs 8% more than before the update, with 15% more events.

`combat-cloud-xeon-4core.json` has these and the older cases with seed 1. The older cases differ from the table above mostly by the machine of that day and by what was added since.

Individual officers cost time and memory. Without them (`--officers off`) the same cases take 11, 22, 76, 137 and 472 ms, with a peak of 15 to 89 MiB. The two are not the same city, because officers change what happens, so part of each difference is not cost; the largest case was even slower without them. Saves grow from 0.6 to 1.0 MiB for the prototype and from 1.6 to 3.2 MiB for the region with 3000 civilians.

## Many characters at once

```bash
cmake --build build --target metrosim_agent_benchmark metrosim_combat_benchmark metrosim_character_audit
build/metrosim_agent_benchmark Simulation/Data 60    # 10 to 500 characters outdoors, one hour
build/metrosim_combat_benchmark 12                   # fights of 10 to 500 people, 12 of each
build/metrosim_character_audit Simulation/Data 24 4  # jumps, overlaps, flickering actions: 24 hours, 4 seeds
```

Results before and after: [COMMAND.md](../Documentation/COMMAND.md#performance).

## Officers

```bash
python3 Benchmarks/evaluate_officers.py --name my-machine
```

Prototype district, 180 days, seeds 1 to 8. The change columns remove one part of the model and compare city by city. ± is a 95% interval, and bold means that it excludes zero. With this many comparisons, one or two would do so by chance.

| | Full model | No planning | No learning | No uncertainty | Random choices |
|---|---|---|---|---|---|
| Best permitted approach chosen | 73% ±2 | −1 ±3 | **−6 ±3** | +1 ±3 | **−53 ±2** |
| Average loss against the best approach | 0.014 ±0.001 | 0.000 | **+0.008 ±0.003** | −0.001 | **+0.085 ±0.001** |
| Error in the believed severity | 0.058 ±0.001 | **−0.001 ±0.001** | −0.001 | **+0.078 ±0.001** | **−0.006 ±0.002** |
| Calls for assistance that were needed | 65% ±2 | −1 ±2 | 0 ±3 | **−24 ±3** | +1 ±3 |
| Likeness to oneself in other weeks | 0.982 ±0.001 | **−0.015 ±0.003** | 0.000 | −0.001 | **−0.018 ±0.002** |
| Likeness to colleagues | 0.855 ±0.004 | **−0.116 ±0.012** | −0.003 | −0.003 | **+0.077 ±0.005** |
| Cases of misconduct | 17 ±2 | **+6 ±4** | 0 ±2 | −3 ±4 | **+168 ±16** |

Rules kept: proportionate response 100%, honest report 99.9%, report on time 98.5%, assistance called when needed 70% ±5, colleagues speaking up about misconduct 30% ±19. State machine violations in 5.8 million samples: none.

What this does and does not show:

- Learning improves the choice of approach, and beliefs with doubt improve judgement of severity and the use of assistance. **Planning does not measurably improve the handling of scenes.** It makes routines steadier.
- The best approach is judged against effects written into the simulation. This measures consistency with the game's own rules, not good policing.
- In an ordinary city nobody was suspended or dismissed in 180 days. Those outcomes appear in tests with low integrity and a poor culture.
- Removing planning, learning or uncertainty changes neither casualties nor public confidence measurably over these eight seeds.
- Extraverts seek out colleagues (correlation 0.80) but hardly talk to residents more (0.08), because crews, not single officers, decide where a vehicle goes.

## Browser observer

In the same container, which has no GPU, headless Chromium drew the prototype district in software at 960 × 540: 6 to 8 frames per second at low detail (0.3 million triangles) and 2 to 3 at medium (2.2 million). This shows that it works, not how fast it is on a real graphics card. **No GPU measurement exists yet.**

One second of a fight in Town12, the same saved city, 960 × 540 at medium detail (`Benchmarks/observer.mjs`, results in `observer-cloud-xeon-4core.json`):

| | Before the combat update | After |
|---|---|---|
| The page's own work per picture, median | 9.7 ms | 7.5 ms |
| 95% of the pictures within | 14.0 ms | 9.4 ms |
| Draw calls | 1,156 | 774 |
| Triangles | 3,404,872 | 2,443,477 |
| A whole picture, drawn in software | 1,051 ms | 865 ms |

What is out of view or far away is not animated, or less often, and equipment has simpler models at a distance. The last line is a processor imitating a graphics card. It says nothing about the
frame rate on a real one, which nobody has measured; `--gpu` does so on a machine that has one.

## Physical layer

```bash
node Benchmarks/physical/run.mjs --name my-machine
```

```bash
node Benchmarks/physical/browser.mjs --name my-machine --gpu
```

The training yard with different numbers of autonomous people, on the same 4-core container. First without a viewer, one thread. The limit for real time is 16.7 ms per tick.

| People | Per tick | 95th percentile | Ticks per second | Times real time | Process memory |
|---|---|---|---|---|---|
| 10 | 0.23 ms | 0.41 ms | 4,322 | 72 | 97 MiB |
| 50 | 0.66 ms | 1.02 ms | 1,506 | 25.1 | 108 MiB |
| 100 | 1.35 ms | 1.78 ms | 743 | 12.4 | 108 MiB |
| 200 | 2.59 ms | 3.35 ms | 386 | 6.4 | 109 MiB |
| 400 | 6.20 ms | 7.95 ms | 161 | 2.7 | 132 MiB |

The library reserves 128 MiB of address space at the start, and no case needed more.

Then in headless Chromium at 1280 × 720, with built models at medium detail. **There is no graphics card in this machine**, so the frame rate shows software drawing. The other columns are what the page itself costs the processor.

| People | Frames per second (software) | Physics per tick | Poses per frame | Submitting the drawing | JavaScript heap |
|---|---|---|---|---|---|
| 10 | 7.6 | 0.5 ms | 0.6 ms | 4.0 ms | 39 MiB |
| 50 | 4.2 | 1.3 ms | 1.9 ms | 11.0 ms | 37 MiB |
| 100 | 2.7 | 2.1 ms | 3.3 ms | 20.4 ms | 59 MiB |
| 200 | 1.6 | 3.6 ms | 5.4 ms | 35.9 ms | 63 MiB |

`backends.mjs` compares physics libraries; its result led to decision 10.

## The four places side by side

```bash
node Benchmarks/modes.mjs --name my-machine --out Benchmarks/results/modes-my-machine.json
```

```bash
node Benchmarks/bodies.mjs
```

The first visits the training yard, the Living City, an operation and the generated region in a browser. Measured on a cloud computer with 4 Xeon cores, medium detail, 640 x 360, on 1 January 2027. The last column was drawn by **SwiftShader, which is software**. It says nothing about a graphics card, and nobody has measured one. "Work of the page" is timed with drawing switched off.

| Place | Core or yard: 1 simulated second | Core memory | People, vehicles near | Work of the page per frame, before | after | Page memory | Draw calls | Triangles | Whole picture, software |
|---|---|---|---|---|---|---|---|---|---|
| Training yard, 40 people | 42 ms | none | 40, 3 | 19.6 ms | 19 ms | 55 MB | 1443 | 1.5 M | 0.42 s |
| Living City (Town12) | 0.02 ms | 204 MB | 4, 5 | 8 ms | 8.6 ms | 176 MB | 480 | 5.2 M | 1.53 s |
| Operations Mode (Town12) | 0.16 ms | 206 MB | 12, 2 | 11.1 ms | 11.1 ms | 301 MB | 585 | 4.7 M | 0.99 s |
| Generated region | 0.01 ms | 118 MB | 2, 11 | 7.6 ms | 7.4 ms | 139 MB | 286 | 7.0 M | 0.69 s |

Few people were outside at the places that were measured, and nobody fell or was seated close by at that moment. So the table shows that the new parts cost next to nothing while they are idle, and the differences between before and after are within the noise. What they cost when they have work to do is measured by the second command, without a browser:

| Work in one frame | Median | 95th percentile |
|---|---|---|
| 1 person falling with their own limbs | 0.4 ms | 3.2 ms |
| 6 (limit at medium) | 1.0 ms | 5.6 ms |
| 12 (limit at high) | 1.8 ms | 3.9 ms |
| 20 (limit at ultra) | 3.2 ms | 6.8 ms |
| Keeping 160 figures out of 500 walls and 60 vehicles | 0.1 ms | 0.4 ms |
| 200 vehicles on springs | 0.2 ms | 0.3 ms |

## Unreal Engine

Not measured. The project has not been run in Unreal.

### Traffic trial: paired career-policy regression probe

The traffic-control trial changes event timing, including the institution's later
outcomes. To reproduce the paired training and welfare experiment, build the core,
then compile the probe against its static library (on Linux, using CMake's default
build directory):

```bash
g++ -std=c++20 -O2 -I Simulation -I . Benchmarks/traffic_policy_probe.cpp build/libmetrosim_core.a -o build/traffic_policy_probe
for seed in $(seq 15 22); do build/traffic_policy_probe Simulation/Data "$seed"; done
```

Use the same probe against the previous commit's build for comparison. The raw
observations for this trial are in `results/traffic-career-policy-trial.json`.
These are outcome measurements, not throughput or a claim of statistical significance.


### Leadership budget diagnostic (v7/v8)

Build the C++ core, then run the same probe against either version:

```bash
g++ -std=c++20 -O2 -ffp-contract=off -I Simulation -I . Benchmarks/leadership_budget_probe.cpp build/libmetrosim_core.a -o build/leadership_budget_probe
for seed in 1 2 3 4; do build/leadership_budget_probe Simulation/Data "$seed"; done
```

The probe uses the same intervention as `simulation.effects_365`. It records both the general balance and cash allocated to internal accounts, plus costs and fleet distance. The [summary](results/leadership-budget-v8.json) and [monthly observations](results/leadership-budget-v8.csv) separate the former from combined cash; these remain fictional simulation outcomes. The original general balance acceptance condition still fails in two cases. The odometer migration and reporting changes do not modify that test.


### Stationary road-obstruction trial (v9)

Build the core and world tests, then run:

```bash
build/metrosim_world_tests Simulation/Data obstructions
build/metrosim_world_tests Simulation/Data breakdown
```

The first group checks directed routing costs, live admissions, persistence,
migration and the independently rebuilt index; the second checks actual
breakdown and recovery. The live measurements are repeated simulation
observations, not a calibration or a collision/avoidance benchmark.
See [the recorded results](results/obstruction-v9.json).

## Spectator view

`Benchmarks/spectator.mjs` measures the 3D view with 10 to 250 people in front of one camera, and can compare two checkouts with `--root`. The comparison of before and after the spectator cameras is in [CAMERA.md](../Documentation/CAMERA.md#measurements).

## People in numbers

Two different things, measured apart. **Simulation**: `metrosim_combat_behaviour 8 1000`, the processor time of one simulated second of one fight; nothing is drawn. **Picture**: `spectator.mjs`, the time that the page itself needs for one frame, with the drawing calls switched off. Both on one shared 4-core cloud machine without a graphics card.

| People | Simulation before, median (95 %) | Simulation now | Picture: script | Figures with a skeleton + light models | Drawing calls |
|---|---|---|---|---|---|
| 25 | 0.06 ms (0.14) | 0.07 ms (0.15) | 6 ms (9) | 18 + 7 | 364 |
| 50 | 0.19 ms (0.34) | 0.27 ms (0.46) | 10 ms (13) | 34 + 16 | 583 |
| 100 | 0.49 ms (0.74) | 0.47 ms (0.68) | 13 ms (18) | 58 + 42 | 851 |
| 250 | 1.87 ms (3.21) | 1.30 ms (1.76) | 29 ms (40) | 110 + 140 | 1,433 |
| 500 | 6.18 ms (9.24) | 3.18 ms (4.30) | 35 ms (54) | 110 + 390 | 1,456 |
| 1,000 | 17.25 ms (26.53) | 8.71 ms (12.52) | 49 ms (62) | 110 + 400 | 1,792 |

- One second of a fight of 1,000 now takes less than 1 % of a second. With 25 or 50 people it costs slightly more than before, because they do more.
- **No frame rate is given.** The pictures were drawn by the processor (SwiftShader), which took 0.4 to 2.3 seconds for each. That says nothing about a graphics card, and nobody has measured one yet.
- At "high", at most 110 figures and 400 light models are drawn. So of 1,000 people in the picture, 490 are not drawn, and the last row does not show what 1,000 would cost. The simulation is not affected by that.
- From about 250 people on, the script alone takes longer than a frame at 60 pictures a second has (16.7 ms).

`metrosim_operations_behaviour` counts how people behave in the city's own operations, and `metrosim_ways_on_foot` compares ways through Town12. Results: [`behaviour.json`](results/behaviour.json), [`ways-on-foot.json`](results/ways-on-foot.json), [`spectator-crowd-cloud-swiftshader.json`](results/spectator-crowd-cloud-swiftshader.json). What they mean is in [FRONTLINE.md](../Documentation/FRONTLINE.md#the-audit).

```bash
cmake --build build --target metrosim_combat_behaviour metrosim_operations_behaviour metrosim_ways_on_foot
build/metrosim_combat_behaviour 8 1000
build/metrosim_operations_behaviour Simulation/Data 1 12 8
build/metrosim_ways_on_foot Simulation/Data 300
```
