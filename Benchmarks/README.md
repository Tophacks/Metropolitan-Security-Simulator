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

Individual officers cost time and memory. Without them (`--officers off`) the same cases take 11, 22, 76, 137 and 472 ms, with a peak of 15 to 89 MiB. The two are not the same city, because officers change what happens, so part of each difference is not cost; the largest case was even slower without them. Saves grow from 0.6 to 1.0 MiB for the prototype and from 1.6 to 3.2 MiB for the region with 3000 civilians.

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

## Unreal Engine

Not measured. The project has not been run in Unreal.
