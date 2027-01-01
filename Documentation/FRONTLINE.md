# What came from Frontline

[Frontline](https://github.com/Dynasty9/Frontline) is an open source game by Alexander Dines, written for the Godot engine (MIT). It was reviewed at commit `c75463b970bfa0bd80838715ea5080b1567bb784` for what could make Metropolitan better. Metropolitan keeps its own simulation in C++, its viewer, its city and its people; nothing of Godot is used and there is no second vehicle, navigation or drawing system. Two small functions were translated to C++ ([`Physics/Motion.h`](../Physics/Motion.h), MIT, with the notice). Six scanned CC0 materials came by way of it, and several ideas. Sources, checksums and the licence are in [the notices](../THIRD_PARTY_NOTICES.md#frontline).

![Above before, below after: SUV, ambulance, armoured rescue vehicle, bus, patrol boat and rescue helicopter](images/vehicles_before_after.jpg)

## What was looked at

| In Frontline | Decision | Why |
|---|---|---|
| Vehicles fitted from a shared kit (`vehicle_cab.gd`, `vehicle_body.gd`, construction review) | idea taken | `CityAssets/generators/fittings.py`: one set of seats, wheels, dashboards, door linings, brakes and axles for all vehicles, in Metropolitan's own shapes |
| Packed surface library (`vehicle_materials.gd`) | idea and CC0 pictures taken | one picture of 648 KB serves paint, rubber, cloth, metal, tread plate and rust of all vehicles |
| Dust and spray (`vehicle_fx.gd`) | idea taken | `trail.js`; the ground below the wheels and the weather decide |
| Budgets for each picture, work in the background (`docs/SIMULATION_SCALING.md`) | idea taken | grass and the cores of buildings are worked out a little in each picture |
| Hierarchical search for ways (`hnav.gd`) | **not taken** | see below |
| Motor that brakes before its bearing (`vehicle_motion.gd`, `slew`) | **code taken** | helicopters stop a turn at the right heading instead of creeping towards it |
| Noticing who gets no nearer (`vehicle_driver.gd`, `no_progress`) | **code taken** | a unit that goes round in circles moves all the time; watching for standstill misses it |
| Tasks and orders (`soldier_task.gd`, `soldier_orders.gd`, `squad_order.gd`) | idea taken | [assignments and groups](COMMAND.md) |
| Squad behaviour tree and morale (`squad_brain.gd`) | not taken | military drills; the [combat core](COMBAT_ENGINE.md) has orders, nerve and retreat of its own |
| Shelter and wounds (`soldier_shelter.gd`, `soldier_wounds.gd`) | not taken | they move people in and out of the world at once; here they go through doors and are carried |
| Movement of tanks, aircraft and boats, handling tables | not taken | tuned for a small battlefield; Metropolitan's vehicles have a physical layer of their own |
| Landscape and sky pictures of Poly Haven (CC0) | not taken | Town12 has surfaces of its own that fit its streets; 11 more pictures would mainly make the download larger |
| `assets/infantry/infantry.zip`, music, sound, pictures made by image generators, vehicle designs | excluded | licence, unclear origin, or Metropolitan's own identity |

## Ways through the city

Frontline divides a wide battlefield into tiles and searches first between tiles, then inside them. Town12 has 656 junctions and 1,103 roads: too few for levels of their own. What was tried:

- **A search with exact estimates** for each destination made eight days of the city about 22% faster and found slightly better ways in 0.2% of cases. It was taken out again: those few changed the course of every existing city, save and replay.
- **Keeping ways that were found**: fewer than 0.5% are asked for twice in the same moment.

So how vehicles choose their way is unchanged. What did help is at the other end of the scale. People on their way use five tracks along the pavement at one pace, and used to walk through one another. They now step aside, also around parked cars. This is worked out for the picture only and depends on nothing but where everybody is, so every viewer sees the same and the city runs exactly as before. `Benchmarks/navigation.py`, 24 cities, the same seconds before and after:

| | Before | After |
|---|---|---|
| Walkers inside somebody else, in the city | 812 of 33,718 person-seconds (2.4%) | **0** |
| People inside a car, in the city | 28 | 28 |
| People inside somebody else, in an operation | 10 of 16,848 | 10 |
| Jumps, city and operation | 1 and 9 | 1 and 9 |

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

- **Driving.** Springs, leaning, collisions and getting in and out, the same in the city, in operations and in the yard, are being worked on separately and are not part of this.
- **Trees, bridges, water, rural roads and building interiors** are as they were. Of the plants only grass is new.
- **Convoys** of one agency that return together can still overlap.
- **Dump truck, tow truck and repair truck** got the new wheels and cabs but no new bodies.
- Glass of armoured vehicles is still opaque.
