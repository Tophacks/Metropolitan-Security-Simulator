# Command: what units are given to do

One ledger for every unit of every service: patrol cars, specialist teams, ambulances, fire engines, boats and helicopters. Code: [`Simulation/Command`](../Simulation/Command/State.h). Tests: `command.*`. It does not replace dispatch, shifts or the officers' own decisions. It records what they ask for, watches whether it gets done, and lets a player ask for something in Operations Mode.

## Assignments

Each has a kind (respond, patrol, watch, transport, return), an origin (the crew itself, dispatch, the player), a result (open, completed, interrupted, failed) and a reason.

| What happens | What follows |
|---|---|
| Something more important comes | the old assignment is *interrupted*, the new one begins |
| The crew can no longer go | *failed*, and others are sent at the same moment |
| No nearer to the destination for 12 minutes | a new route, twice; then *failed*, and others are sent |
| Less than a fifth of the tank left | the unit goes to its station first |
| The shift ends, the vehicle breaks down, the call is over | the assignment ends with that reason |

Every ten seconds one sixth of the units is looked at, so each is looked at once a minute, whatever the game speed or picture rate. Everything else happens through events.

## Groups (Operations Mode)

Choose vehicles or officers on the screen (Shift for several), then **To group 1** to **4**. A group can be sent to an incident, on patrol in a district, or called back. Each member says what it is doing, or why it cannot come. A member that cannot come at all is replaced by a free unit of the same kind and service; one that is busy comes when it is finished.

You say where. How they get there, what they do there and whether anybody uses force stays with the people in them. In the **Living City** the minister does not command units: the core refuses these orders, and the panel is not shown.

Commands: `group_member`, `group_task`, `command_together` ([World.h](../Simulation/World/World.h)). They are in the command log, so a replay repeats them.

## The life of a vehicle

Ordered (`establishment`), delivered, given to a division, crewed at the start of a shift, boarded through its doors, sent, driven, parked, refuelled, worn and damaged, serviced or repaired, and back in use. All of it is one `Vehicle` with one `status`, for cars, boats and helicopters alike. New here is **fuel for road vehicles and boats**: a tank follows from the metres driven since it was filled, and is filled at the station below 80%.

## Characters in the street

`metrosim_character_audit` looks at everybody outdoors, each second, at the positions that every viewer gets. Town12 with three times the residents and twice the incidents, four seeds, 24 hours each:

| For each hour of one character | Before | Now |
|---|---|---|
| Seconds inside somebody else | 1.94 | 0.02 (14 hours, two seeds) |
| Jumps of more than 9.5 m | 0.0006 to 0.0013 | 0.0003 to 0.0005 |
| Actions that change back and forth | 0.013 | 0.004 to 0.009 |
| Walking on the spot | 0 | 0 |

What changed, all in the simulation and not in the drawing: whoever arrives takes the nearest free spot; officers walk around people who talk or protest, and a march walks around the crews; stretchers and people under arrest are brought round the houses to the vehicle; whoever is relieved in the street goes home at once; at a planned arrest the crews act once at a time, no matter how many have arrived. People on a walk along the pavement still step aside by a rule that only depends on where everybody is at that moment.

**The same seed gives a slightly different city than before these changes.** Saves and command logs of the same version still repeat exactly.

## Performance

Simulation alone, one core of a shared 4-core cloud machine, no graphics. `metrosim_agent_benchmark`, one simulated hour from nine o'clock; the cost is for one simulated second:

BENCH1

Below 138 there is no smaller city: that many officers are out at nine even without residents. "Stuck" means less than a metre in 15 minutes while on a journey.

Fights, `metrosim_combat_benchmark`, 12 fights of each size, the same shots and results before and after:

| People | Before, median | Now, median |
|---|---|---|
| 10 to 100 | 13 to 385 µs | the same within the noise |
| 250 | 2.28 ms | 1.41 ms |
| 500 | 9.30 ms | 4.42 ms |

At real time even 500 fighters take half a hundredth of the time there is. No graphics card was available, so there are no frame rates here; what drawing costs in software is in [FRONTLINE.md](FRONTLINE.md).

## Not done

- A player cannot command single officers, on purpose. Choosing one means their vehicle and crew.
- Groups hold vehicles; officers on foot without one cannot be put into a group.
- Boats and aircraft are not watched for lack of progress.
- The Unreal view shows no groups.
