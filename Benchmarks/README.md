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

## Unreal Engine

Not measured. The project has not been run in Unreal.
