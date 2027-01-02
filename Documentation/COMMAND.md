# Command: what units are given to do

One ledger for every unit of every service: patrol cars, specialist teams, ambulances, fire engines, boats and helicopters. Code: [`Simulation/Command`](../Simulation/Command/State.h). Tests: `command.*`. It does not replace dispatch, shifts or the officers' own decisions. It records what they ask for, watches whether it gets done, and lets a player ask for something in Operations Mode.

## Assignments

Each has a kind (respond, patrol, watch, transport, return), an origin (the crew itself, dispatch, the player), a result (open, completed, interrupted, failed) and a reason.

| What happens | What follows |
|---|---|
| Something more important comes | the old assignment is *interrupted*, the new one begins |
| The crew can no longer go | *failed*, and others are sent at the same moment |
| No nearer to the destination for 12 minutes, by road or water | a new route, twice; then *failed*, and others are sent |
| A helicopter gets no nearer for 5 minutes | higher, and to another landing place close by, twice; then home, and others are sent. With a patient on board it goes on trying |
| Less than a fifth of the tank left | the unit goes to its station first |
| The shift ends, the vehicle breaks down, the call is over | the assignment ends with that reason |

Every ten seconds one sixth of the units is looked at, so each is looked at once a minute, whatever the game speed or picture rate. Everything else happens through events.

## Groups (Operations Mode)

![The panel of a group of two patrol cars in Operations Mode](images/groups.jpg)

Choose vehicles or officers on the screen (Shift for several), then **To group 1** to **4**. A group can be sent to an incident, told to **wait near** one, sent on patrol in a district, or called back. Each member says what it is doing, or why it cannot come. A member that cannot come at all is replaced by a free unit of the same kind and service; one that is busy comes when it is finished. A crew that is called back leaves a scene at once, unless somebody is in its care or custody.

**Wait near** brings the vehicles to a junction 120 to 700 metres from the incident. They stay there for up to 45 minutes, are not taken for other calls, and go in when you send them. Helicopters wait on their pad. When the incident is over, they go back to their work.

![Group 1 waits near an incident](images/groups-wait-near.jpg)

You say where. How they get there, what they do there and whether anybody uses force stays with the people in them. In the **Living City** the minister does not command units: the core refuses these orders, and the panel is not shown.

Commands: `group_member`, `group_task`, `command_together` ([World.h](../Simulation/World/World.h)). They are in the command log, so a replay repeats them.

## The life of a vehicle

Ordered (`establishment`), delivered, given to a division, crewed at the start of a shift, boarded through its doors, sent, driven, parked, refuelled, worn and damaged, serviced or repaired, and back in use. Each agency repairs small damage in a workshop of its own (two vehicles a day and one more for every ten it has); what is badly broken, or has been in a crash, goes to a contractor or waits. A vehicle with dents stays in service. All of it is one `Vehicle` with one `status`, for cars, boats and helicopters alike. New here is **fuel for road vehicles and boats**: a tank follows from the metres driven since it was filled, and is filled at the station below 80%.

## Characters in the street

`metrosim_character_audit` looks at everybody outdoors, each second, at the positions that every viewer gets. Town12 with three times the residents and twice the incidents, four seeds, 24 hours each:

| For each hour of one character | Before | Now |
|---|---|---|
| Seconds inside somebody else | 1.94 | 0.07 |
| Jumps | 4 in 6,519 hours | 2 in 6,507 hours |
| Actions that change back and forth | 0.013 | 0.010 |
| Walking on the spot | 0 | 0 |

What changed, all in the simulation and not in the drawing: whoever arrives takes the nearest free spot; officers walk around people who talk or protest, and a march walks around the crews; stretchers and people under arrest are brought round the houses to the vehicle; whoever is relieved in the street goes home at once; at a planned arrest the crews act once at a time, no matter how many have arrived. People on a walk along the pavement still step aside by a rule that only depends on where everybody is at that moment.

**The same seed gives a slightly different city than before these changes.** Saves and command logs of the same version still repeat exactly.

## Performance

Simulation alone, one core of a shared 4-core cloud machine, no graphics. `metrosim_agent_benchmark`, one simulated hour from nine o'clock; the cost is for one simulated second:

| Wanted | Out at once (before / now) | Median | 95 % | 99 % | Longest | Journeys that ended | Stuck | Calls given and reached | Memory |
|---|---|---|---|---|---|---|---|---|---|
| 10, 25, 50, 100 | 138 / 139 | 5 → 2 µs | 20 → 13 µs | 57 → 54 µs | 0.1 ms | 219 of 240 → 223 of 243 | 0 | 6 of 6 | 136 to 159 MB |
| 250 | 205 / 200 | 8 → 4 µs | 33 → 25 µs | 132 → 135 µs | 0.3 ms | 588 of 648 → 557 of 604 | 0 | 14 of 14 | 245 → 242 MB |
| 500 | 353 / 331 | 16 → 9 µs | 72 → 57 µs | 346 → 298 µs | 0.7 → 0.8 ms | 1406 of 1497 → 1272 of 1358 | 0 | 13 of 14 | 438 → 415 MB |

The others were still on their way when the hour was over. Every size was saved, loaded and continued with the same result. "Before" is the code of this branch before the command work; it had no ledger, so there are no calls to count.

There is no smaller city than 138: that many officers are out at nine even without residents. A town with enough residents for 500 had 331 to 353 people out at that hour. "Stuck" means less than a metre in 15 minutes while on a journey.

Fights, `metrosim_combat_benchmark`, 12 fights of each size, the same shots and results before and after:

| People | Before, median | Now, median |
|---|---|---|
| 10 | 9 µs | 9 µs |
| 25 | 32 µs | 29 µs |
| 50 | 83 µs | 74 µs |
| 100 | 260 µs | 198 µs |
| 250 | 1.56 ms | 0.91 ms |
| 500 | 6.27 ms | 3.04 ms |

At real time even 500 fighters take a third of one percent of the time there is. No graphics card was available, so there are no frame rates here; what drawing costs in software is in [FRONTLINE.md](FRONTLINE.md).

## Not done

- A player cannot command single officers, on purpose. Choosing one means their vehicle and crew.
- Groups hold vehicles; officers on foot without one cannot be put into a group.
- The Unreal view shows no groups.
