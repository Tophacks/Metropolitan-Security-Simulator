# Engagements

Encounters in which many people act at once. The simulation moves everybody ten times a second; the picture only plays that back.
All ratings, equipment figures and outcomes are fictional game values.

## Status

**One system runs fights in the city: `Simulation/Events` (Standoff, Formation, Factions, Firearms, Entry).** The separate engine in
`Simulation/Combat` is on its way out. It is off in the city and stays only until the sandbox no longer needs it.

`python3 Tools/command_centre/server.py --sandbox`, then `observer.html?camera=engagement`:

* *Rival groups in the city* stages a fight in the city's own system (`Simulation/Events/Staging.cpp`): up to 16 residents on each side,
  how many of ten have a firearm, and a seed. The Tactical camera shows it and the ordinary speed buttons apply. Only the beginning is
  arranged; the call to the police and everything after it is the city's.
* The other scenarios use the old engine and move the clock themselves.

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

`ctest -R engagement`: `movement`, `force`, `saves`, `natural` (switches the city hook on), `cost`, and
`clash` (the staged fight in the city's own system).
