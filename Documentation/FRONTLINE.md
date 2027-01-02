# What came from Frontline

[Frontline](https://github.com/Dynasty9/Frontline) is an open source game by Alexander Dines, written for the Godot engine (MIT). It was reviewed at commit `c75463b970bfa0bd80838715ea5080b1567bb784` for what could make Metropolitan better. Metropolitan keeps its own simulation in C++, its viewer, its city and its people; nothing of Godot is used and there is no second vehicle, navigation or drawing system. Two small pieces of code were translated to C++ ([`Physics/Motion.h`](../Physics/Motion.h), MIT, with the notice). Six scanned CC0 materials came by way of it, and several ideas. Sources, checksums and the licence are in [the notices](../THIRD_PARTY_NOTICES.md#frontline).

![Above before, below after: SUV, ambulance, armoured rescue vehicle, bus, patrol boat and rescue helicopter](images/vehicles_before_after.jpg)

## The audit

The second look went through the source of each part again. A change of outcomes was no reason to leave something out. Saves stay readable, and a replay is exact within a version.

| State | Meaning |
|---|---|
| **In** | it does here what it does there |
| **Partly** | the useful part is here, the rest is named |
| **Could come** | suitable, not done |
| **Redundant** | Metropolitan has a part that does the same, or measured better |
| **Excluded** | licence, unclear origin, or Metropolitan's own identity |

### People who decide

| Frontline (`scripts/game/soldiers`) | State | What it does there | Here, and what was missing before |
|---|---|---|---|
| `soldier_task.gd`, `soldier_orders.gd` | **In** (written anew) | One task at a time, kept until done; orders of the squad give way to what the man does | `Duty` in `Combat/Engine`: fight, aid, regroup, dress. Before, people chose again each second and ran to and fro |
| `squad_order.gd` | **In** (written anew) | A squad's order with its place and time | `Order` and `Squad`; what is left of a squad joins another (`with`) |
| `squad_brain.gd` | **Partly** | Drills as a tree, morale, leader's calls, retreat by bounds | Nerve, pressure, withdrawal and rally were there. New: succession of leaders, closing up, regrouping, nobody lies in the open waiting. Left out: dugouts, barrages, tanks |
| `soldier_shelter.gd` | **Partly** | Going under cover, and being moved into shelters at once | Hurt people are pulled out of the line of fire, by somebody who can, along a way that can be walked. Nobody is moved at once |
| `soldier_wounds.gd` | **In** (written anew) | Wounded men are found, carried and treated; light wounds slow them | Aid, pulling, dressing light wounds; then the city's own ambulances, hospital and recovery take over |
| `vehicle_driver.gd`, `no_progress` | **In** (code, MIT) | Notices a driver who gets no nearer | `physics::Progress`: cars, boats, helicopters and people in a fight |

There is still one combat core and one state. Nothing of Frontline runs beside it.

`metrosim_operations_behaviour`, Operations Mode, twelve cities and 92 fights each (`Benchmarks/results/behaviour.json`):

| For 1,000 seconds of one person | Before | Now |
|---|---|---|
| Hindered: wants to go and gets nowhere | 31.4 | **1.5** |
| Inside somebody else | 7.9 | **0.7** |
| Begins and stops again at once | 15.3 | 8.2 |
| In the open under fire, doing nothing about it | 11.0 | 7.8 |
| Far from their leader | 65.9 | 18.6 |
| Fallen people whom somebody reached | 72 of 935 | **498 of 868** |
| Seconds until then | 47 | 10 |
| Fights that the services won | 73 of 92 | 76 of 92 |
| Jumps | 0 | 0 |

### Ways

| Frontline | State | Why |
|---|---|---|
| `hnav.gd`: tiles of 16 m, entrances, a small graph, repair of changed tiles | **Redundant**, after a measurement | see below |
| Dangerous ground costs more on the way | **Could come** | people here go from shelter to shelter, but their way does not weigh danger |
| Giving way, keeping apart | **In** (own) | crowds: `Physics/Crowd`; fights: nobody ends a step inside somebody else |
| `vehicle_driver.gd`: turning in three moves, arcs in bends, gaps in traffic | **Redundant** | Metropolitan's lanes, parking and braking do this for a city |

`metrosim_ways_on_foot` sends people on 1,200 journeys through Town12, once by the game's way of finding them and once by a search in two levels like `hnav.gd`. "Length" is compared with the shortest way over a grid of one metre.

| | The game before | The game now | Two levels, like `hnav.gd` |
|---|---|---|---|
| Arrived, 10 to 40 / 110 / 300 / 700 m | 100 / 100 / 100 / 91 % (100 of each) | 100 / 100 / 99.7 / 99.7 % | 100 % |
| Length, median | | 0.95 to 1.00 | 1.02 to 1.04 |
| First step of a journey | | 0.2 to 0.9 ms | 0.35 to 1.4 ms |
| Each further step | | 0.05 ms | none |
| Memory for the grid | | none | 552 MB |
| Before the first journey | | nothing | about 6 s |

So it was not replaced. The comparison did show a fault: on long ways, people turned back and forth between two corners and did not arrive. They now always go to the place from which the rest is shortest, and that cannot turn round. The two who do not arrive start in the same closed yard. This moves people in the simulation itself and not in the picture. It is now a part of the [engine library](ENGINE.md).

In the picture, people on a pavement step aside for each other and for parked cars (`Benchmarks/navigation.py`, 24 cities): 812 of 33,718 person-seconds inside somebody else before, none after.

How vehicles choose their way is unchanged. A faster search was tried and taken out again: Town12 has 656 junctions, too few for levels, and fewer than 0.5% of all ways are asked for twice at the same moment.

### Vehicles and aircraft

| Frontline | State | Here |
|---|---|---|
| `vehicle_motion.gd`, `slew` | **In** (code, MIT) | helicopters end a turn at the right bearing |
| Repair in the field, crews who leave a wreck | **Partly** | Agencies have workshops of their own, and dented vehicles stay in service. Before, a crash of any kind meant a contractor. After three days of constant operations 57 of 150 patrol cars are ready (4 of 150 before) |
| Squads waiting near their goal | **In** (own) | the order *Wait near* of a group, see [COMMAND.md](COMMAND.md) |
| Tanks, guns, boats with weapons, handling tables | **Excluded** | another kind of game, and Metropolitan has vehicles of its own |

### Movement of people

| Frontline | State | Here |
|---|---|---|
| `mocap_retarget.gd`, `mixamo_clips.gd` | **In** (written anew) | [a tool for recordings](ANIMATION.md) that you have a licence for. None is included |
| `skinned_ragdoll.gd` | **Redundant** | the ragdoll of the training yard, also used in the city |
| `humanoid_motion.gd`, `humanoid_gait.gd` | **Redundant** | `pose.js`, `gait.js` |
| `rifle_animation_controller.gd` | **Could come** | walking in eight directions, once recordings exist for it |

### Drawing and scale

| Frontline | State | Here |
|---|---|---|
| Work spread over pictures, budgets | **In** (idea) | grass, cores of buildings |
| Index of places for neighbours | **In** (own) | a grid in the combat core: a fight of 1,000 costs less than half |
| Crowds of baked poses (`MultiMesh`) | **In** (own) | people in the distance are drawn in one call for each model |
| Plans in turns, nearby people together | **Partly** | units are looked at in six shares; the combat core still asks everybody each second |
| Work on several threads | **Could come** | the order of results must not depend on it |
| Vehicles fitted from a shared kit, packed surfaces, dust | **In** (idea, CC0 pictures) | `fittings.py`, `trail.js` |

### Not for Metropolitan

| | Why |
|---|---|
| `assets/infantry/infantry.zip` (Mixamo, MoCap Online) | **Excluded**: not under MIT. It was not opened. Its README says that no rights pass on |
| Music and sound, pictures from image generators, designs of vehicles | **Excluded**: origin unclear, or not ours |
| Landscape and sky pictures of Poly Haven (CC0) | **Redundant**: Town12 has surfaces that fit its streets |
| `bots/`, AI benchmark, several players | **Excluded**: nothing here would use them |

## Drawing

98% of the triangles in a street of the centre were buildings, most of them behind other buildings. `horizon.js` keeps the steepest slope that is covered in each direction and leaves out what is completely below it. `Benchmarks/occlusion.mjs` draws the same picture with and without it at 15 places, and once more after moving the camera: **no pixel differs**. At six of the places buildings could be left out, which saved 1 to 37% of all triangles; in the open and from the air nothing changes. In a narrow street of Harrowgate (the table below) it is half or more: 10.0 million triangles with hidden buildings drawn, 3.6 to 5.1 million without, in the same view. Choosing takes a few milliseconds more, once for every four metres that the camera moves.

Crowds, the same place in the centre, high detail, drawn by software at 320 × 180 (`Benchmarks/spectator.mjs`). The people are a load for the drawing only and not simulated. *Script* is the page's own work per picture without drawing and does not depend on a graphics card:

| People nearby | Drawn in full | Triangles, millions | Draw calls | Script, median / 95% / 99%, ms | Picture, ms |
|---|---|---|---|---|---|
| 10 | 8 | 9.8 → 4.3 | 681 → 620 | 6.5 / 9.6 / 31.2 → 6.6 / 8.7 / 9.1 | 1648 → 672 |
| 25 | 16 | 10.0 → 4.5 | 721 → 653 | 7.3 / 10.6 / 12.5 → 7.1 / 10.1 / 11.5 | 1693 → 841 |
| 50 | 32 | 10.4 → 4.7 | 798 → 708 | 9.2 / 12.2 / 12.9 → 8.1 / 10.4 / 11 | 1761 → 731 |
| 100 | 58 | 11.0 → 6.0 | 970 → 959 | 12.8 / 15.8 / 19.4 → 11 / 13.7 / 14.6 | 1889 → 1099 |
| 200 | 109 | 11.2 → 6.6 | 1137 → 1191 | 17 / 22.1 / 23.5 → 20.4 / 27.8 / 30 | 2029 → 1252 |
| 500 | 110 | 12.7 → 7.3 | 1857 → 1808 | 33.8 / 41.2 / 44.6 → 31.7 / 38.8 / 46.2 | 2346 → 1503 |

**No frame rate on a graphics card has been measured.** The development computer has none. `node Benchmarks/spectator.mjs --gpu` measures it at 1920 × 1080 on a computer that has one.

The detail of the vehicles costs up to 3,400 triangles more for boats and helicopters; cars stay where they were. All are within the same limits as before (12,000, 5,500 and 2,400 in the three levels), and a vehicle needs up to four more draw calls nearby.

## What is not done

- **Danger on the way** is not weighed, and the combat core uses one thread.
- **Trees, bridges, water, rural roads and building interiors** are as they were. Of the plants only grass is new.
- **Convoys** of one agency that return together can still overlap.
- **Dump truck, tow truck and repair truck** got the new wheels and cabs but no new bodies.
- Glass of armoured vehicles is still opaque.
- **No recorded movement** is included, and the tool for them has not seen a real file of Mixamo.
