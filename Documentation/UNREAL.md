# Unreal Engine setup

> **The Unreal project has not been compiled or opened yet.** It was written on a machine without Unreal. The simulation inside it is tested, but expect compile errors in the thin layer around it. Fixing those is task 21 in [TASKS.md](TASKS.md).

## 1. Install the engine
1. Install the [Epic Games Launcher](https://store.epicgames.com/download) and sign in. An Epic account is free.
2. Open **Unreal Engine > Library**, press **+**, choose **5.8** and install.
3. On Windows, install Visual Studio 2022 with "Game development with C++".

Epic recommends 32 GB of memory and a graphics card with at least 8 GB for general work. The low profile below aims at less, but nobody has measured it.

## 2. Open this project
1. Build the models: `python -m CityAssets build`.
2. Right-click `Game/MetropolitanSecurity.uproject` and choose **Generate Visual Studio project files**.
3. Open the project and let it compile. If the editor only says that modules could not be compiled, build from Visual Studio to see the errors.
4. Run **Tools > Execute Python Script** with `Game/Scripts/import_assets.py`.
5. Create an **Empty Level** or **Basic** level, save it and press **Play**. The city builds itself; grey boxes stand in for models that are not imported.

| Key | Action |
|---|---|
| 1 to 6 | free, street, vehicle, person, headquarters, aerial camera |
| N | next subject |
| P | pause |
| , and . | slower and faster |

The scenario and seed are in **Project Settings > Game > Metro City**.

### Check on the first import
- Vehicles face along +X and are the right size (a patrol car is 5 m long).
- Building entrances face the street. The code assumes that imported fronts face +Y.
- Each model arrives as one mesh. If not, turn on **Combine Static Meshes** in the glTF import settings.

## 3. Low-end computers
Set **Settings > Engine Scalability Settings** to **Low**. `Config/DefaultScalability.ini` then turns off Lumen and virtual shadows and shortens the view distance. Stay with the prototype district. If Unreal itself is too heavy, use the browser observer, which shows the same simulation.

## 4. Large maps
The prototype district is about a kilometre across and needs no streaming. For the six-district region, create the level from the **Open World** template, which turns on World Partition, with 256 m cells and a loading range of 768 m as a starting point. The city actor creates its instances when play begins, so World Partition will not stream them until they are split into one actor per cell. That is not done yet.

## 5. City Sample
City Sample needs an Epic login and a strong computer, so each person installs it themselves. Epic's documentation for it recommends a 12-core processor at 3.4 GHz, 64 GB of memory and an SSD.

1. In the Launcher or on [Fab](https://www.fab.com), find **City Sample** and add it to your library. It is free.
2. Choose **Create Project**, engine version **5.8**, in a folder **outside this repository**, for example `UnrealSamples/CitySample`.
3. Keep that copy unchanged. Make a second copy, `CitySampleDev`, for experiments.
4. In the development copy, open the small map first. The first start compiles shaders and can take a long time.

Read the licence shown on the Fab page before reusing anything. **Never commit City Sample files here**, not even changed ones. `.gitignore` blocks the usual names.

What to study, for task 26:

| System | Question |
|---|---|
| Mass Entity and Mass Traffic | Can the core's agents drive Mass entities, with Mass's own traffic decisions switched off? |
| ZoneGraph | Can lanes be generated from `City::roads()`? |
| Crowds | How are the nearest people swapped for full characters? |
| Building generation | Could our own buildings use the same layout method? |
| Chaos vehicles | What does deformation cost for one parked car? |

StateTree and Smart Objects suit what people do at a place, such as queueing. Where they go must stay with the core, or replays will no longer match.
