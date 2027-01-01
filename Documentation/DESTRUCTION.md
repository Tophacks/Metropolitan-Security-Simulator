# Destruction and reconstruction

Damage is part of the city's state. A picture of damage is always worked out from that state and is never kept anywhere else.

![Fire, a breached office, and a building and a road under repair in the browser observer](images/destruction.jpg)

Impulse, severity and every material below are invented for play. They do not describe real weapons, explosives or structures.

## The one rule

An open `Damage` record **is** the breakage. It lists which components of a target are lost (`hits`) and how far the repair has come. Nothing else stores it, so the only way to mend something is to take its record through all eight stages. Do not add a timer, a reset or a "clean up" that skips this. Routine road resurfacing, fleet care and fleet overhauls leave recorded damage alone; tests check it.

## Components

Every target is divided in advance (`Physics/Fracture.h`).

| Target | Components | What the two losses mean |
|---|---|---|
| Building | a ring of up to 5 columns per side and 6 levels | windows, wall |
| Road | 8 sections, 2 sides | surface |
| Vehicle | front, right, rear, left | windows, bodywork |
| Street furniture | each lamp, bench or bin on its own | the whole piece |

A blow breaks the component that it hits and, weaker, those nearby. Windows give way long before walls. Fire climbs. When a report does not name a component, the simulation picks a likely one.

## Reporting damage

| Command | a | b | c | x |
|---|---|---|---|---|
| `report_impact` | kind: 0 road, 1 building, 2 vehicle, 3 street furniture | which one | component, or -1 | impulse |
| `report_physical_damage` | same | same | same | severity 0 to 1 |
| `report_injury` | key of a person | | | severity 0 to 1 |

`report_impact` lets the target's material decide what breaks, and refuses a blow too weak to leave a mark. Both are recorded, so a replay needs no physics engine. Fires, storms, collisions and failing infrastructure create the same records from inside the simulation.

## Life of a repair

1. Damage before the survey is finished joins the open record. Later damage starts a new record.
2. New damage on a running job destroys finished work on the parts it hits. That work must be paid for again.
3. The first quarter of the work clears debris. Then components are rebuilt one after another.
4. Each day of work takes labour, money and materials in proportion. If money or materials run out, the crew waits. After five days it leaves. Finished work stays, and another contract continues from there.
5. A badly damaged building closes the street below it until the debris is cleared. A lightly damaged road loses part of its capacity; a badly damaged one closes.
6. The target returns to service after it passes inspection. Another open record on the same target keeps its own damage.

## Settings

All of these can be set in a scenario under `damage_model`. Anything left out keeps its default.

```json
"damage_model": {
  "materials": {"masonry": {"capacity": 45, "labour": 1.2}},
  "facades": {"house": "timber", "office": "concrete"},
  "road_closure": 0.35,
  "stand_down_days": 5,
  "debris_per_site": 60
}
```

Materials: glass, masonry, concrete, timber, cladding, asphalt, bodywork, furniture. Each has `threshold`, `capacity`, `shed` (pieces of debris), `flammability`, `labour` and `tonnes`. The remaining settings and their defaults are in `DamageModelDef` in `Simulation/World/Scenario.h`.

## Drawing it

`visibleSites` in `Simulation/World/View.h` gives each viewer the damage near the camera: components with their losses and repair progress, debris at rest, fire, smoke and worksite equipment. It is computed on request, so a district looks the same after a camera change, streaming or loading a save.

It is bounded: 40 sites, 600 pieces of debris and 700 m by default, at most 60 pieces per site and 240 steps for each piece. Debris physics is worked out in the core and gives the same result every time; the viewer only plays back the fall.

- **Browser observer:** `Tools/command_centre/static/destruction.js`. It hides, moves or replaces pieces of the panels in `CityAssets/Specifications/destruction.json`. Fire and smoke use a fixed number of particles.
- **Unreal:** `City::sites`, `fixtures` and `cellNear` in the bridge, which are tested. The actor shows debris, broken street furniture and worksites. Holes in walls, dents, fire and smoke are not drawn there yet, and none of the Unreal layer has been compiled.

## Limits

- The holes are drawn on the outside of a building. There are no interiors, and buildings do not collapse.
- Debris does not block people or vehicles by itself. Closures and lost lanes do.
- Moving vehicles do not collide physically in the simulation; a collision is an incident with a severity.
- Damage that falls outside the budget is still simulated, only not drawn.
