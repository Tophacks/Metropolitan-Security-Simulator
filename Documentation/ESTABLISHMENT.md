# The security establishment

The Director appoints the heads of agencies, sets their budgets and policies, and judges the results. Everything below that is decided inside the agencies. The core refuses an order to appoint a deputy or commander, and there is no command for deploying a team or buying equipment.

![Officers wearing and holding issued equipment](../CityAssets/Renders/characters_equipped.jpg)

![The specialist teams](../CityAssets/Renders/characters_teams.jpg)

![What they brought with them](../CityAssets/Renders/equipment_specialist.jpg)

## How it works

**Leaders.** An official has fourteen abilities and traits, a management philosophy, relationships and a memory of what they did and how it ended. Every month a chief lists the possible steps, estimates each one's effect as they see it, looks one step ahead and picks one. Poor judgement blurs the estimate, a philosophy changes what matters, and experience changes what is tried again. The code is in `Simulation/Establishment/Executive.cpp`.

**Searches.** Candidates come from the agency, other agencies, other cities and professional bodies. You see a career, references, interview answers and, if you pay for it, an assessment. All of them carry errors, and candidates tend to flatter themselves. No view contains the real values, and a test checks this. Dismissing a chief costs money and stability, and an acting chief runs the agency until you or the agency fills the post.

**Divisions.** There are eighteen kinds, and three more in cities with written law: tactical medical, armoured rescue and technical support. A chief opens one when the need, people and money are there, and closes one that is seldom needed when money is short. Each has a commander, members, vehicles, readiness and a history.

**Equipment.** Every item is a separate record with a condition, a holder, a division and the item it replaced. Commanders ask, officials with authority approve, suppliers deliver late, badly or not at all. Items wear out, are inspected, repaired, lost and accounted for. The catalogue is fictional, and its numbers are game values. A scenario can replace it.

**Contacts.** A violent incident can lead to a confrontation. Its result depends on training, the state of the equipment and chance, in abstract numbers. Lawful assemblies never lead to one. Injuries heal over days or weeks.

**Oversight.** Complaints pass through screening, review and a hearing. Serious ones go to an independent commission. Each agency is reviewed every year on twelve measures, without a single grade. Chiefs can object to a policy. An unlawful order cannot be forced through.

## For other modules

| You need | Use |
|---|---|
| State of a crew's equipment, 0 to 1 | `est::crewReadiness(sim, unit)`, or `readiness` in `detail?kind=crew` |
| What each officer wears and holds | `GET /api/detail?kind=crew&id=<unit>`: model, attachment point, and holstered, carried or worn |
| Recent contacts | `establishment.encounters` in the state |
| To report a fall, collision or debris | command `report_physical_impact` with person, kind (0, 1, 2) and severity from 0 to 1 |
| To watch somebody | `observer.html?follow=officer:<id>`, `division:<id>` or `incident:<id>` |

Models are exported to `CityAssets/Exports/equipment/<id>_LOD<n>.glb` with the origin at the grip or mount and +X forward. Characters have an empty named `SOCKET_<name>` on the matching bone.

## Together with the police work

Members, posts and money exist once. `Simulation/Institutions` keeps the posts, careers, shifts and running costs described in [Police operations](POLICE_OPERATIONS.md). This module decides who a chief chooses for a post, which divisions exist, and what equipment each member carries.

- `Agency::equipment` is the mean condition of the kit of its members, and a crew starts its shift with what was issued.
- Preparedness pays for upkeep. What the Director's policies pay for training, welfare and equipment counts toward the chief's discretionary spending. Repairs that the agency still has to pay for are held back first.
- Injuries in a contact also change an officer's health and memories.
- `detail?kind=member` gives the service record of anyone. `kind=officer` adds the character and exists only in a city with individual officers.

## What was measured

**These figures were measured before this module was joined with police operations, individual officers and destruction. They have not been repeated since.**

`Tools/experiments/leadership.py` starts the same city, with the same seed, staff and budget, and changes only the first chief of one agency. Six philosophies share identical abilities. "Poor" and "strong" differ in ability instead. Nobody plays. The full results are in [experiments](experiments).

**One year, 6 seeds**

| Chief | Most frequent decisions | Equipment bought | Conduct | Morale | Stability |
|---|---|---|---|---|---|
| Steward | savings 39%, maintenance 26% | $79k | 0.77 | 0.73 | 0.71 |
| Expansionist | equipment 31%, training 21%, new divisions 11% | $135k | 0.77 | 0.73 | 0.68 |
| Community guardian | welfare 26%, policy advice 18% | $83k | 0.79 | 0.73 | 0.71 |
| Reformer | training 33%, policy advice 17%, audits 11% | $100k | 0.78 | 0.74 | 0.68 |
| Traditionalist | no change 31%, welfare 29% | $80k | 0.79 | 0.73 | 0.72 |
| Operator | training 30%, equipment 21% | $114k | 0.79 | 0.71 | 0.67 |
| Poor leader | no change 30%, welfare 24% | $80k | 0.68 | 0.68 | 0.67 |
| Strong leader | training 28%, equipment 21% | $122k | 0.84 | 0.76 | 0.74 |

**What this shows**
- Philosophy changes decisions, spending and structure. Over five years the expansionist spends $240k on equipment and has 7.0 divisions. The steward spends $128k and has 5.4.
- Ability changes conduct, morale and stability.
- Consequences are slow. After 30 days the scores of all eight are practically the same. Only their decisions differ.
- **Philosophy hardly changes the outcome of incidents while money is sufficient.** After one year all eight lie between 0.90 and 0.92. After five years so do they, and most first chiefs have left by then, which evens out the rest.
- **A budget cut makes leadership count.** With the police share reduced to 26%, three years later the steward scores about twice as high on incident outcomes as the expansionist (0.53 against 0.27) after closing divisions. The strong leader lets the fewest incidents expire: 868, against 1,786 for the poor one. These figures come from 3 seeds.

These are a handful of seeds without confidence intervals. Treat differences of 0.03 or less as noise.

**Speed.** 360 days of the prototype district take 4.5 s, against 4.2 s before this work (median of 3, same machine). Peak memory rises from 36.5 to 43 MiB and a save from 1.9 to 2.3 MiB.

## State of the work

| State | Parts |
|---|---|
| Implemented and tested | Everything under "How it works"; replay, saving and loading; loading saves made before this existed; models, attachment points and poses; the command-centre screens |
| Experimental | The balance of the numbers. Observer visuals: figures at a scene stand in fixed places beside their vehicle, a contact is shown when it is reported and not acted out, and the sound has been run but not judged by ear. Hazard robots have a model but are not placed in the scene |
| Not tested | Unreal Engine. The plugin compiles the new core sources in its engine-free test, but nobody has opened the project in Unreal, and no physics engine sends `report_physical_impact` yet. The observer has been run only with software rendering |
