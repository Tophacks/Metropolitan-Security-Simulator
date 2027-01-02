# Operations Mode

One generated operation follows the next in a city that keeps what they cost. Most of them are fights between a group and the services, or between two groups with the services in the middle.
The city, people, vehicles, equipment and care are those of the living city; the fights use the shared combat core ([COMBAT_ENGINE.md](COMBAT_ENGINE.md)). Everything is fictional and abstract, and no real event, organisation or procedure is reproduced.

## Playing

Start the game with Town12 (the normal shortcut, or `python Tools/command_centre/server.py --town12 --open`). The main menu offers **Operations Mode**, **Living City** and the **Training yard**. *New campaign* asks how to play, how often things come to a fight and for a city number. The same number and settings give the same campaign.

| | Who decides | What you do |
|---|---|---|
| **Watch** | Commanders choose the teams and the goal | Follow the operations |
| **Command** | You choose the teams and the goal; the people in them decide the rest | Send teams within the funds, by kind or one by one; keep some in reserve and call them; send more or call them back; press forward, hold, pull back or let them judge; hand over to the commanders and take over again |
| **Sandbox** | Either | Choose the operation, place, group, its numbers and weapons, difficulty, intensity, hour and weather |

- A card names the operation, where it is and what is known. When it is over, the card says what came of it, what it cost and what is carried into the next one.
- The camera goes to the place, follows arriving crews and then those who move or fire, and shows the rooms when it is indoors. *All cameras* gives every other view; *Back to the operation* returns.
- With the speed on *Automatic*, time is quick between operations and on the way, and real as soon as there is danger or a decision for you. Choosing a speed turns this off, *Pause* stops the clock, and orders can be given while it stands.
- *Replay* shows the recording, *Next operation now* skips the rest of the pause, *Hold here* stops the clock.

In Command, a plan that nobody makes is made by the commanders after 25 minutes of the city's time, so a call is never left without an answer.

## What is generated

The generator (`Simulation/Events/Campaign.cpp`) arranges only the beginning. From there on officers, residents, groups and commanders decide as at any other time, so an operation can end with words, with a surrender, with injuries or with nothing at all.

| Beginning | What is arranged | What is not |
|---|---|---|
| A group holds a street or a piece of open country | The group, its people and weapons, where they stand, a reserve behind them, shelter in the open | Who comes, who moves where, who gives up, runs or falls, who wins |
| A group has taken a building | The same, with people in several rooms | The way through the house, and all of the above |
| Two groups fight | Both, already at it when the call comes | Whether the services come between them or wait, and with whom they fight |
| Armed person in the street | A resident with a short temper, a street that crews can reach, a caller | Whether they give up, run, threaten or fire; who comes |
| Two groups meet | Two groups that are not at peace, as many members as are fit and at large, a street | Whether they talk, hold, press or leave; whether the police come in time |
| Planned arrest at a home | A case file with a warrant for somebody who may be armed or has said they will not come out, held by a service with the power to arrest: municipal, provincial or federal | Which crews and specialists go, how they enter, whether the person is there, armed or willing |

The same beginning does not follow itself while another is possible, and the district changes. No operation begins within the last 50 minutes of a shift, when most teams are on their way home. Operations get harder over about twelve: tempers, numbers and weapons grow. The campaign draws from its own random numbers, so the living city is not affected by it.

## What stays

A campaign is an ordinary city with a record of its operations. Injured officers are away until they recover, vehicles go to repair, some with dents stay in service, ammunition and budgets are used up, people in custody are missing from their group,
and groups remember their fights. The record is `World::campaign` (`Simulation/World/Campaign.h`) and is only written to saves of a campaign.

Campaigns are saved in the folder `operations` inside the folder of the saves. A campaign cannot be loaded as a living city or the other way round. The game saves a campaign by itself after each operation, and the city that is left when the other mode opens; both are called *Autosave*.

## What people do for each other

They keep to one thing until it is done. Somebody who is hit in the open is pulled behind shelter by a colleague who can, and then treated. Light wounds are dressed in a quiet moment. A squad that loses its leader gets another one; one that has only a few people left joins the next. The report counts who was brought to shelter, whose wounds were dressed, which squads came together again, and which vehicles have dents, are out of service or lost. What this changed is measured in [FRONTLINE.md](FRONTLINE.md#people-who-decide).

![An officer who was hit is pulled behind a vehicle by a colleague](images/pulled-to-shelter.jpg)

## Places

Streets of every kind, homes, blocks of flats, shops, offices, works and warehouses come from Town12. The fields, farms and orchards at its edge serve as rural and open ground: about one in four strongholds is there, and *Open country* in the Sandbox makes it all of them. Town12 has nothing to hide behind in a field, so boulders, trunks and low walls are placed for the fight. They are part of the simulation: people walk round them, and shots do not pass.
There is no forest in Town12 and none has been made.

## Measuring

`metrosim operations --scenario Simulation/Data/town12.json --profile action --seed 1 --count 12` plays a campaign without a view and prints what there was to see. `Benchmarks/firefights.py` sums up many and keeps three things apart:

- **Dangerous**: somebody with a weapon and officers, or two groups, face each other.
- **Firefight**: fire was returned at least twice, and there were at least six shots.
- **Sustained**: a firefight with four or more people shooting, over 30 seconds or longer.

Ten campaigns of ten operations for each profile, before and after this overhaul (`Benchmarks/results/firefights-before.json`, `firefights-after.json`):

| | Realism | Action | High intensity |
|---|---|---|---|
| Dangerous encounter | 79% → 84% | 79% → 93% | 76% → 96% |
| **Firefight** | 0% → 52% | 4% → 87% | 3% → 87% |
| Sustained firefight | 0% → 44% | 2% → 78% | 0% → 79% |
| Median time until the first shot, simulated | none → 276 s | 208 s → 291 s | 263 s → 283 s |
| Median length of the fire | none → 115 s | 43 s → 127 s | 10 s → 82 s |
| Median number of people in it | none → 18 | 4 → 17 | 5 → 18 |
| Specialist teams there | 32% → 70% | 46% → 95% | 39% → 92% |
| Ended without a shot | 96% → 47% | 61% → 9% | 56% → 8% |
| Somebody surrendered | 56% → 51% | 14% → 64% | 17% → 68% |
| Different outcomes | 12 → 19 | 17 → 14 | 13 → 13 |

The time until the first shot is that of the city. With the speed on *Automatic* most of it passes quickly.

### Movement

`society.engagements` follows everybody through 23 fights (4,639 seconds): nobody jumps, the place in the fight and in the city are always the same, 12 times two people stood closer than 40 cm for a second, and nobody walked without getting anywhere for five seconds. While there is shooting, people take a step in about one second of three.

### Cost

Simulation only, on a shared cloud machine that was also running tests:

| | Median | 95 of 100 below |
|---|---|---|
| One second of the whole city, no fight | 0.04 ms | 0.23 ms |
| One second of the whole city with a fight of about 11 people, at most 23 | 0.41 ms | 1.04 ms |

10, 25, 50 and 100 people in the core alone are in [COMBAT_ENGINE.md](COMBAT_ENGINE.md#cost).

What has to be drawn at 1280 × 720, at the same place in the city centre with an operation on the way:

| Quality | Draw calls | Triangles |
|---|---|---|
| Low | 603 | 1.8 million |
| Medium | 648 | 3.5 million |
| High | 615 | 4.3 million |

It was drawn without a graphics card, so this says nothing about frame rates. Nobody has measured those on real hardware yet.

### Pictures

All of them are from the running game, drawn without a graphics card.

| | |
|---|---|
| ![A fight in a street](images/operations_street.jpg) | ![Two groups fight across a park wall](images/operations_two_groups.jpg) |
| ![In the fields](images/operations_country.jpg) | ![A taken building](images/operations_indoors.jpg) |
| ![Command](images/operations_command.jpg) | ![The report, and what is carried on](images/operations_report.jpg) |

## Limits

- An armed person, two groups who only meet and a planned arrest still rarely come to a firefight, and that is meant. They are the rest of the campaign, and there are more of them in Realism.
- Living City has its own rules for encounters. It does not use the combat core yet.
- Vehicles are shelter and transport. They have no weapons and are not destroyed.
- Squads keep their people together, but two services do not plan together.
- Smoke indoors has its effect but is not drawn.
- Services do not command an operation together; the first commander leads the side.
- Figures, faces, wounds, sounds and the setting for blood belong to the visual overhaul, which is a separate change.
- Frame rates were only seen with software rendering, which says nothing about a computer with a graphics card.
