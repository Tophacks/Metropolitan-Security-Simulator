# Metropolitan Security Simulator

You are the Director of Metropolitan Security. You choose the heads of agencies, set policy, share out money and answer for the results. You do not drive the patrol car, deploy a team or buy a radio. The agencies, their staff, the traffic and several hundred residents run themselves, and they keep going while you look away.

![The district observer, showing a repair site](Documentation/images/observer.jpg)

Free and open source. The code is Apache-2.0 and the original assets are CC BY 4.0. Everything is fictional.

## Status

This is an early prototype.

| Part | State |
|---|---|
| Simulation core (C++20, no dependencies) | Works. Tested with GCC and Clang, and with address and undefined-behaviour sanitizers |
| Establishment: recruitment, divisions, equipment, procurement, oversight | Works. See [how it behaves and what was measured](Documentation/ESTABLISHMENT.md) |
| Command centre (browser) | Works. Policy, leadership searches, budgets, agency files, map, incidents, repairs, history, saves |
| 3D observer (browser, WebGL) | Works. Ten cameras, animated people in their issued equipment, vehicles, damage and worksites |
| Asset library | 106 original assets at 3 levels of detail, generated and validated by script |
| Unreal Engine 5.8 project | **Written, but never compiled or run in Unreal.** Its engine-free half is built and tested |
| City Sample, NVIDIA features | Not started. See [Unreal setup](Documentation/UNREAL.md) and [NVIDIA](Integrations/NVIDIA.md) |

## Start in five minutes

You need CMake 3.20 or later, a C++20 compiler and Python 3.11 or later.

```bash
cmake -S . -B build && cmake --build build --config Release
```

```bash
python3 Tools/command_centre/server.py
```

Open http://127.0.0.1:8710. For the 3D view, build the models once and then choose "3D observer" in the dashboard:

```bash
pip install -r CityAssets/requirements.txt -r CityAssets/requirements-blender.txt && python -m CityAssets build
```

`bpy` needs one exact Python version. If pip cannot find it, see [CityAssets in the onboarding guide](Documentation/ONBOARDING.md#assets).

## What is simulated

- **Fourteen agencies** in the region scenario and three in the prototype district, each with staff, vehicles, stations, budgets and legal powers. Jurisdiction can be contested.
- **Leaders** with experience, integrity, loyalties and memory. They request money, propose reforms and make mistakes. Vacancies weaken an agency.
- **Chiefs who run their own agency.** They appoint deputies and commanders, open and close specialist divisions, buy and maintain equipment, and object to orders they think are wrong. You learn about candidates through interviews and references, never through numbers.
- **Residents** with homes, jobs and opinions. Confidence depends on what they see happen.
- **Events** that lead to other events. Lawful demonstrations are a right in this simulation and are never treated as violence.
- **Damage that stays** until someone inspects it, pays for it and rebuilds it, in eight stages, with contractors, materials and closed roads.
- **Exact replay.** The same scenario, seed and orders give the same city, down to the last bit. Tested between GCC and Clang on Linux; other systems have different maths libraries and are not tested yet.

## Find your way

| | |
|---|---|
| [ARCHITECTURE.md](ARCHITECTURE.md) | How the parts fit together |
| [CONTRIBUTING.md](CONTRIBUTING.md) | How to make a change |
| [Documentation/ONBOARDING.md](Documentation/ONBOARDING.md) | Your first day |
| [Documentation/TASKS.md](Documentation/TASKS.md) | Work you can pick up now |
| [ROADMAP.md](ROADMAP.md) | Where this is going |
| [Benchmarks/README.md](Benchmarks/README.md) | Measured performance |

Not affiliated with or endorsed by NVIDIA, Epic Games or any public agency.
