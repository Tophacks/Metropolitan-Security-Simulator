# Engagements

Encounters in which many people act at once. The simulation moves everybody ten times a second; the picture only plays that back.
All ratings, equipment figures and outcomes are fictional game values.

## Status

* **The sandbox works.** `python3 Tools/command_centre/server.py --sandbox`, then `observer.html?camera=engagement`.
  Choose the scenario, the numbers and a seed. The wheel changes the distance; N or a click on a name follows one person; the Free
  camera also works.
* **In the city it is off** (`World::engagements.enabled`). Armed standoffs are run by `Simulation/Events/Standoff.cpp`.
  `Simulation::engagementTakes` can hand them over. Before it is switched on, one difference must be settled: Standoff records
  defensive force only above a perceived danger of 0.82, and officers here can act on less.

## Parts

| Where | What |
| --- | --- |
| `Simulation/Combat/Types.h` | the state that is saved |
| `Ground` | walls, houses, floors, stairs, shelters, paths |
| `Senses`, `Mind`, `Groups` | what each believes, decides, and hears from a leader; formations |
| `Force`, `Motion` | use and record of force, injuries, aid, arrest; movement without overlaps |
| `Host.cpp` | staging, and the way into and out of the city |
| `View.cpp` | what the picture is told |
| `Tools/command_centre/static/engagement*.js` | the picture and its panel |

## Limits

Doors are openings. There are no explosives, vehicles in combat or destructible shelter. At most 16 on each side, 12 bystanders.

## Tests

`ctest -R engagement`: `movement`, `force`, `saves`, `natural` (switches the city hook on), `cost`.
