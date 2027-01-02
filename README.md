# Metropolitan Security Simulator

You are the Director of Metropolitan Security. You choose the heads of agencies, set policy, share out money and answer for the results. You do not drive the patrol car, deploy a team or buy a radio. The agencies, their staff, the traffic and several hundred residents run themselves, and they keep going while you look away.

![The district observer, showing a repair site](Documentation/images/observer.jpg)

Free and open source. The code is Apache-2.0 and the original assets are CC BY 4.0. Everything is fictional.

## Status

This is an early prototype. The integrated regional alpha candidate is described in [the acceptance checklist](Documentation/ALPHA.md). The command centre opens on the minister’s briefing, with a first-week review based on actual simulation records.

| Part | State |
|---|---|
| Simulation core (C++20, no dependencies) | Works. Tested with GCC and Clang on Linux and Visual Studio on Windows, and with address and undefined-behaviour sanitizers |
| Establishment: recruitment, divisions, equipment, procurement, oversight | Works. See [how it behaves and what was measured](Documentation/ESTABLISHMENT.md) |
| Operations Mode (browser, Town12) | Works. Generated fights between groups and the services one after the other, to watch, to command or to set up in a sandbox, automatic cameras and pace, replays, persistent campaigns with their own saves. See [OPERATIONS.md](Documentation/OPERATIONS.md) |
| Command centre (browser) | Works. Policy, leadership searches, officers, budgets, agency files, map, incidents, repairs, history, saves |
| 3D observer (browser, WebGL) | Works. Six spectator cameras and the named ones, animated people in their issued equipment, vehicles, broken windows and walls, debris, fire, smoke and worksites |
| [Physical layer](Documentation/PHYSICAL.md) (browser) | Works. Walk, drive and interact on foot, in the city or a training yard. Frame rate not yet measured on a graphics card |
| Asset library | 148 original assets at 3 levels of detail; [CARLA Town12](CityAssets/Town12/LICENSE.md) streets, buildings, plants and street furniture (CC BY 4.0). The patrol car is CARLA's [police car](Documentation/CARLA_ASSETS.md); all other vehicles and the people are original |
| Unreal Engine 5.8 project | **Written, but never compiled or run in Unreal.** Its engine-free half is built and tested |
| City Sample, NVIDIA features | Not started. See [Unreal setup](Documentation/UNREAL.md) and [NVIDIA](Integrations/NVIDIA.md) |

## Start in five minutes

You need CMake 3.20 or later, a C++20 compiler and Python 3.11 or later.

```bash
cmake -S . -B build && cmake --build build --config Release
```

```bash
python3 Tools/command_centre/server.py --town12
```

`--town12` opens the alpha on the streets of CARLA's Town12, with its buildings, trees and street furniture. They are in `CityAssets/Town12`, so there is nothing to download. `--region` and starting without an option open the older cities, which have no CARLA content.

Open http://127.0.0.1:8710. For the 3D view, build the models once and then choose "3D observer" in the dashboard:

```bash
pip install -r CityAssets/requirements.txt -r CityAssets/requirements-blender.txt && python -m CityAssets build
```

`bpy` needs one exact Python version. If pip cannot find it, see [CityAssets in the onboarding guide](Documentation/ONBOARDING.md#assets).

To walk around yourself, choose "On foot" in the observer. The training yard needs no build at all: `python3 Tools/command_centre/server.py --yard`, then http://127.0.0.1:8710/physical.html.

## What is simulated

- **Fourteen agencies** in the region scenario and three in the prototype district, each with staff, vehicles, stations, budgets and legal powers. Jurisdiction can be contested.
- **A working service.** Municipal, provincial, federal, marine and specialist agencies run their own shifts, from briefing to handover, and their own careers, from the academy to retirement. [How it works, and what leaders change](Documentation/POLICE_OPERATIONS.md).
- **Independent oversight** that audits every agency and gives advice they may refuse.
- **Leaders** with experience, integrity, loyalties and memory. They request money, propose reforms and make mistakes. Vacancies weaken an agency.
- **Officers** with a personality, memories, friends and career plans. They patrol, talk to residents, call for help, write reports, learn, make mistakes and answer for misconduct. See [Officers](Documentation/OFFICERS.md).
- **Chiefs who run their own agency.** They appoint deputies and commanders, open and close specialist divisions, buy and maintain equipment, and object to orders they think are wrong. You learn about candidates through interviews and references, never through numbers.
- **Residents** with homes, jobs and opinions. Confidence depends on what they see happen.
- **Events** that lead to other events. Lawful demonstrations are a right in this simulation and are never treated as violence.
- **Damage that stays** until someone inspects it, pays for it and rebuilds it, in eight stages, with contractors, materials and closed roads. Windows, walls, road sections, vehicle sides and street furniture break and are repaired one by one. See [Destruction](Documentation/DESTRUCTION.md).
- **Exact replay.** The same scenario, seed and orders give the same city, down to the last bit. Every change is tested for this with GCC and Clang on Linux, and the older scenarios also with Visual Studio on Windows. In Town12, Windows and Linux round some geometry differently, so their cities slowly drift apart; on one system the replay is exact. macOS is not tested yet.

## Find your way

| | |
|---|---|
| [ARCHITECTURE.md](ARCHITECTURE.md) | How the parts fit together |
| [Documentation/CAMERA.md](Documentation/CAMERA.md) | Cameras, spectator, drawing and its measurements |
| [Documentation/VISUALS.md](Documentation/VISUALS.md) | How the city looks, what changed and what is open |
| [Documentation/FRONTLINE.md](Documentation/FRONTLINE.md) | What was taken from the open source game Frontline, what not, and what it brought |
| [Documentation/PHYSICAL.md](Documentation/PHYSICAL.md) | Bodies, vehicles and the player |
| [Documentation/ENGINE.md](Documentation/ENGINE.md) | The part that another game could use |
| [Documentation/ANIMATION.md](Documentation/ANIMATION.md) | How people move, and how to bring recorded movements, for example from Mixamo |
| [Documentation/COMMAND.md](Documentation/COMMAND.md) | What units are given to do, groups, and what was measured |
| [Documentation/AVIATION.md](Documentation/AVIATION.md) | Helicopters |
| [Documentation/EMERGENCY.md](Documentation/EMERGENCY.md) | Driving, scenes, rescue and searches, with eight demonstrations |
| [CONTRIBUTING.md](CONTRIBUTING.md) | How to make a change |
| [Documentation/ONBOARDING.md](Documentation/ONBOARDING.md) | Your first day |
| [Documentation/TASKS.md](Documentation/TASKS.md) | Work you can pick up now |
| [Documentation/POLICE_OPERATIONS.md](Documentation/POLICE_OPERATIONS.md) | Agencies, careers and leadership |
| [Documentation/CHARACTERS.md](Documentation/CHARACTERS.md) | How people are made, and how good they are |
| [ROADMAP.md](ROADMAP.md) | Where this is going |
| [Benchmarks/README.md](Benchmarks/README.md) | Measured performance |

Not affiliated with or endorsed by NVIDIA, Epic Games or any public agency.

### Character playtest

Choose any original character in the 3D observer or training yard. The optional [native Town12 police preview](Documentation/TOWN12_CHARACTER_PREVIEW.md) uses the official CARLA runtime separately; it is not the integrated Town12 alpha.

## Disclaimer

Metropolitan Security Simulator is a fictional game designed to provide a realistic simulation of metropolitan life, public safety, government institutions and emergency response.

Although the game strives for realism, its characters, institutions, laws, jurisdictions and events are fictional.

The developers do not endorse or condone violence of any kind, unlawful conduct, discrimination, misconduct or abuse of authority.

The game takes no position on real-world policing controversies, allegations, investigations, misconduct or legal proceedings, whether past, present or future. It is not intended to comment on, criticize or endorse any real-world police service, government, military organization or individual.

All gameplay outcomes exist within a fictional simulation and do not represent the political, personal or professional views of the developers.

This game is intended for entertainment and does not constitute legal, professional or operational guidance.
