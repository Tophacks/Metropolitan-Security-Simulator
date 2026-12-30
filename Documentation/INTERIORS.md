# Inside the buildings (Town12)

Every one of the 7,544 buildings in Town12 has a plan: rooms, corridors, stairs, doors and furniture. The plan is worked out from the building itself (its kind, size, floors and main door), so it is the same on every visit, after loading and on every machine, and it takes no room in a saved game. `Simulation/World/Interior.cpp` makes the plans.

## Rooms

| Building | On the ground floor and above |
|---|---|
| Police station, police headquarters | Reception, briefing room, equipment room, dispatch, custody, garage workshop, investigations, offices, command, interview, meeting and staff rooms |
| Hospital | Reception, treatment rooms, wards, offices, staff rooms |
| Prison | Reception, custody, offices, staff rooms |
| Government offices | Reception, offices, meeting rooms, command, staff rooms |
| Homes | Living rooms, kitchens, bedrooms |
| Shops, schools, factories, warehouses | Shop floors and stores, classrooms, workshops, stores |

Wide floors get more rooms of the same kinds. Deep buildings get several corridors joined by a passage. No room is wider than 10 m.

## Who is inside

Nobody is added for show. The people in a building are the officers, detained persons, patients and residents whom the simulation places there, with their own name, uniform, injuries and case. Where they go inside follows from what they are doing (`Simulation/Events/Indoors.cpp`, once a minute):

| What the simulation says | Where they go |
|---|---|
| Crew at the start of a shift | Briefing room, then the equipment room, then the garage |
| Crew called to an incident | Garage |
| Crew back from an incident, at the end of a shift | Office to write reports, handover in the briefing room |
| Casework, investigators | Investigations |
| Communications staff | Dispatch |
| Commanders, briefing for a planned arrest | Command, or the lectern of the briefing room |
| Detained | A cell |
| Injured in hospital | A ward |
| Police in a home during a planned arrest | Through its rooms, one after another |

They walk through doors, along corridors and by the stairs at walking pace. The position inside is saved. It does not change any decision or draw random numbers.

## Watching

"Inside" in the observer shows one floor at a time: from above, from a camera in the corridor, or following one person. "Next" goes to the next building, camera or person. Homes show their rooms, but not who is in them, unless police are inside. `observer.html?follow=inside:<building>` opens a certain building.

The minister can look but cannot tell anybody in a building what to do.

## Limits

- The camera changes between the city and the inside. You cannot walk through the door on foot, and the windows of the city show nothing of the rooms.
- Walls and furniture have no physical collision. People keep to paths that avoid the walls, and may cross a piece of furniture when they leave a seat.
- When a room and all others of its kind are full, some people share a place.
- The garage has workbenches. The vehicles stand outside, where the simulation parks them.
- What residents do in shops, schools and offices is worked out for whoever looks. Nothing depends on it.
- Furniture is made of simple shapes. None of it comes from CARLA.
