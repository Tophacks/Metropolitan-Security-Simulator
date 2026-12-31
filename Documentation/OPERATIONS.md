# Operations Mode

One generated operation follows the next in a city that keeps what they cost. It uses the same city, people and encounter system as the living city
([COMBAT.md](COMBAT.md), [SOCIETY.md](SOCIETY.md)); there is no second combat engine. Everything is fictional and abstract, and no real event, organisation or procedure is reproduced.

## Playing

Start the game with Town12 (the normal shortcut, or `python Tools/command_centre/server.py --town12 --open`). The main menu offers **Operations Mode**, **Living City** and the **Training yard**.
*New campaign* asks how often things come to a fight and for a city number. The same number and profile give the same campaign.

- A card names the operation, where it is and what is known. When it is over, the card says what came of it and what is carried into the next one.
- The camera goes to the place, follows arriving crews, shows the encounter near and from above, and shows the rooms when it is indoors. *All cameras* gives every other view; *Back to the operation* returns.
- With the speed on *Automatic*, time is quick between operations and on the way, and real as soon as there is danger. Choosing a speed turns this off.
- *Replay* shows the recording of the encounter, *Next operation now* skips the rest of the pause, *Hold here* stops the clock.

## What is generated

The generator (`Simulation/Events/Campaign.cpp`) arranges only the beginning. From there on officers, residents, groups and commanders decide as at any other time, so an operation can end with words, with a surrender, with injuries or with nothing at all.

| Beginning | What is arranged | What is not |
|---|---|---|
| Armed person in the street | A resident with a short temper, a street that crews can reach, a caller | Whether they give up, run, threaten or fire; who comes |
| Two groups meet | Two groups that are not at peace, as many members as are fit and at large, a street | Whether they talk, hold, press or leave; whether the police come in time |
| Planned arrest at a home | A case file with a warrant, held by a service with the power to arrest: municipal, provincial or federal | Which crews and specialists go, how they enter, whether the person is there, armed or willing |

The same beginning does not follow itself while another is possible, and the district changes. Operations get harder over about twelve: tempers, numbers and weapons grow. The campaign draws from its own random numbers, so the living city is not affected by it.

## What stays

A campaign is an ordinary city with a record of its operations. Injured officers are away until they recover, vehicles go to repair, ammunition and budgets are used up, people in custody are missing from their group,
and groups remember their fights. The record is `World::campaign` (`Simulation/World/Campaign.h`) and is only written to saves of a campaign.

Campaigns are saved in the folder `operations` inside the folder of the saves. A campaign cannot be loaded as a living city or the other way round. The game saves a campaign by itself after each operation, and the city that is left when the other mode opens; both are called *Autosave*.

## Parts that can be used elsewhere

`World/Campaign.h` and `Events/Campaign.cpp` know nothing of the user interface. What takes part in an encounter is described by `Force` (`Events/Forces.h`): a person, crew, specialist team or group with a side, strength, losses and present task.
Personnel, vehicles, equipment, health and supply are the general systems of the simulation. What is tied to policing are the ways an operation can begin and the rules of the standoff.

## Measuring

`metrosim operations --scenario Simulation/Data/town12.json --profile action --seed 1 --count 12` plays a campaign without a view and prints what there was to see. `Benchmarks/operations.py` sums up many.
Only seconds of standoff and of groups face to face count as danger; reports of crimes do not.

Twelve campaigns of twelve operations in each profile (`Benchmarks/results/operations.json`):

| Profile | Beginning | Operations | With danger | Median danger | With shots | Detained (without force) | Officers / others hurt | Services there |
|---|---|---|---|---|---|---|---|---|
| Realism | Armed person | 64 | 83% | 40 s | 0% | 63 (49) | 0 / 0 | 3.06 |
| Realism | Two groups | 42 | 100% | 115 s | 19% | 22 (10) | 0 / 5 | 1.64 |
| Realism | Planned arrest | 38 | 55% | 25 s | 0% | 34 (21) | 0 / 0 | 2.08 |
| Action | Armed person | 59 | 83% | 180 s | 36% | 47 (22) | 5 / 11 | 3.41 |
| Action | Two groups | 45 | 100% | 50 s | 31% | 4 (0) | 0 / 35 | 1.38 |
| Action | Planned arrest | 40 | 68% | 95 s | 20% | 30 (17) | 0 / 0 | 2.58 |
| High intensity | Armed person | 56 | 86% | 148 s | 39% | 44 (17) | 5 / 11 | 3.04 |
| High intensity | Two groups | 50 | 100% | 80 s | 54% | 16 (4) | 0 / 63 | 1.7 |
| High intensity | Planned arrest | 38 | 50% | 140 s | 29% | 31 (11) | 1 / 0 | 2.13 |

Nobody died in these 432 operations. A campaign of twelve took 1.4 to 1.9 seconds to compute without a view, with four running at once.

## Limits

- Three kinds of beginning. There are no rural operations: Town12 has no rural district.
- A third to a half of the planned arrests pass without a dangerous encounter. That is meant, but it can be a quiet few minutes.
- Specialist teams often arrive after a meeting of groups is over, because those last about a minute.
- Services do not command an operation together; each crew answers to its own service.
- Characters, animation, sound and effects are those of the 3D observer. Configurable blood and casualty animations belong to the visual overhaul and are not part of this change.
- Frame rates were only seen with software rendering, which says nothing about a computer with a graphics card.
