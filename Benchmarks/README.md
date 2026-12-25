# Benchmarks

```bash
python3 Benchmarks/run.py --name my-machine
```

Only measured results belong here. To add yours, commit the file it writes to `results/`.

## Simulation core

| Case | Per simulated day | Times real time | Events per second | Peak memory |
|---|---|---|---|---|
| Prototype, 500 civilians | 13 ms | 6,493,907 | 2,252,618 | 15 MiB |
| Prototype, 2000 civilians | 26 ms | 3,378,970 | 1,974,558 | 21 MiB |
| Prototype, 8000 civilians | 81 ms | 1,067,429 | 1,631,397 | 55 MiB |
| Region, 3000 civilians | 167 ms | 517,335 | 1,257,439 | 38 MiB |
| Region, 12000 civilians | 421 ms | 205,307 | 1,069,781 | 89 MiB |

This is a headless, single-threaded run: Intel Xeon at 2.1 GHz in a 4-core cloud container, median of 3. The highest game speed, 100×, needs 6,000 times real time.

## Browser observer

In the same container, which has no GPU, headless Chromium drew the prototype district in software at 960 × 540: 6 to 8 frames per second at low detail (0.3 million triangles) and 2 to 3 at medium (2.2 million). This shows that it works, not how fast it is on a real graphics card. **No GPU measurement exists yet.**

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

## Unreal Engine

Not measured. The project has not been run in Unreal.
