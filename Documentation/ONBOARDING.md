# Your first day

Set aside about an hour. You do not need Unreal, Blender or a graphics card.

## 1. Build and test

| System | Install first |
|---|---|
| Windows | Visual Studio 2022 with "Desktop development with C++", CMake, Python |
| macOS | Xcode command line tools, CMake, Python |
| Linux | `g++` 13 or `clang` 18, CMake, Python |

```bash
cmake -S . -B build && cmake --build build --config Release
```

```bash
ctest --test-dir build -C Release -j4 --output-on-failure
```

Every change is built and tested on Linux and on Windows. Nobody has tried macOS yet, so reporting how it goes there is a valuable first contribution.

The same checks pack a Windows installer that brings its own Python and 3D models: open the run under "Actions" on GitHub and download `MetropolitanSecurityPreview-Setup`. It is not signed, so Windows will warn about it.
The Command centre shortcut opens the six-district region; First district
opens the original three-agency scenario, and Training yard starts the
standalone physical demo. Region saves are kept in a separate `region-saves`
folder so earlier district saves remain unchanged.

## 2. Meet the city

Start `python3 Tools/command_centre/server.py`, open http://127.0.0.1:8710 and spend ten minutes as Director. Appoint a police chief, cut a budget, and see what happens over a month.

## 3. Read three files

`ARCHITECTURE.md`, then `Simulation/World/Simulation.h`, then the folder of the area that interests you.

## 4. Change something small

Edit a number in `Simulation/Data/incident_types.json`, rebuild nothing, restart the server and see the effect. Then pick a "first task" from [TASKS.md](TASKS.md).

## Assets

```bash
pip install -r CityAssets/requirements.txt -r CityAssets/requirements-blender.txt
```

`requirements.txt` is enough to generate and validate shapes. `requirements-blender.txt` adds Blender's Python module for exporting and rendering. Each `bpy` release supports one Python version (5.3 needs Python 3.13), so make a virtual environment with that version.

| Command | Does |
|---|---|
| `python -m CityAssets list` | lists the assets |
| `python -m CityAssets validate` | checks size, budget, winding, sockets and skinning |
| `python -m CityAssets build` | writes GLB files to `CityAssets/Exports` (not committed) |
| `python -m CityAssets render` | renders the review sheets |
| `python -m CityAssets clips` | exports the animation clips that the browser plays |
| `python -m CityAssets registry` | updates `ASSET_REGISTRY.md` after you change an asset |
| `python -m CityAssets people` | measures characters: proportions, movement, defects |

To add a vehicle, copy an entry in `CityAssets/Specifications/vehicles.json`, change it, run `registry` and look at a render. People work the same way: see [CHARACTERS.md](CHARACTERS.md).

## Asking for help

Open a draft pull request or an issue with what you tried. An unfinished question is better than a lost afternoon.
