# The shared combat core

`Simulation/Combat/Engine.h` is the part of the game that lets sides, squads and people fight. It includes nothing but the random numbers and basic types of the simulation. It knows no police, law, city, budget or building.
Living City keeps its present rules for encounters between officers and residents ([COMBAT.md](COMBAT.md)), so that its behaviour does not change; [Operations Mode](OPERATIONS.md) uses the core for its fights. Both share people, equipment, vehicles, injuries, care, inquiries, buildings, movement and drawing.

All numbers belong to a game. They describe no real weapon, and the behaviour is a set of abstract game rules, not a procedure.

```
Simulation/Combat/Engine          sides, squads, roles, weapons, nerve, shelter, orders, smoke, aid, outcome
        ^ asks for walls, floors and shelter            | events: shot, wounded, order, surrender, over
Simulation/Events/BattleGround    streets, buildings, vehicles and terrain of the city, as an Environment
Simulation/Events/Engagements     what is about police: which teams come, cost, arrest, inquiry, consequences
Simulation/World/Campaign         missions, engagements, settings, funds
        ^ state for the view, commands of the player
Tools/command_centre/static       command.js, battle.js, terrain.js
```

## What a game provides

| Part | In the core | What the game says |
|---|---|---|
| Factions | `Side`: name, objective, resolve, whether it surrenders, whom it fights | Who they are and why |
| Organisation, hierarchy | `Squad` with a leader; the next one takes over | What stands behind a squad (`host`), ranks |
| Roles | `RoleDef`: weapon, protection, pace, nerve, skill, medic, shield, leader, smoke, scout | A list of its own, or `commonRoles()` |
| Equipment | Kind of weapon, magazines, smoke, protection | Which things exist, who owns them, their condition |
| Movement, environment | `Environment`: sight, one step, free places, shelter | Any map. `Field` is a ready one with boxes |
| Health | Harm, falling, aid, stable | What a wound means afterwards |
| Behaviour | `Tuning`: accuracy, aggression, endurance, length | A profile |
| Command | `Will` for a side, `Order` for a squad, reserves | Who may give orders, and what they cost |
| Events | `Event` for everything that happens in a second | Effects, sound, records, consequences |
| Saves | `io` for every type; missing keys keep their default | The file around it |

`Tests/simulation/combat_tests.cpp` plays the core alone, with roles, names and a field that have nothing to do with police. It is the test that the core has not grown a dependency.

## One second

1. Each side counts itself and gives its squads orders every few seconds: hold, advance, go round, support, gather, withdraw or wait in reserve. The `Will` of a commander limits the choice.
2. Everybody able looks for whom they see, moves toward a goal, goes into shelter, fires, loads, helps somebody or loses their nerve. Pressure from shots close by, wounds and losses lower the nerve. Whoever has fired from a place for a while changes it. People keep to one duty until it is done: fight, aid, regroup or dress a wound. Somebody who is hurt in the open is pulled to shelter first. What is left of a squad joins another, and a lost leader is replaced.
3. A fight ends when only one side is able, when everybody has left, or when it has lasted too long.

The same state and random numbers give the same second, also after a save. The core never reads a clock and never draws from a random stream other than the one it is given.

## Cost

`metrosim_combat_benchmark` measures the core alone: processor time of one simulated second, nothing is drawn. Twelve fights for each size on one core of a shared cloud machine that was also running tests (`Benchmarks/results/combat-engine.json`), counted while at least three quarters of the people were able:

| People who fight | Median | 95 of 100 seconds below |
|---|---|---|
| 10 | 0.01 ms | 0.03 ms |
| 25 | 0.04 ms | 0.07 ms |
| 50 | 0.10 ms | 0.17 ms |
| 100 | 0.33 ms | 0.60 ms |

Drawing them is a different cost and is not in these numbers.

## What a military game would still need

This list was asked for; none of it has been begun.

1. **A library of its own.** Done: `metrosim_engine`, see [ENGINE.md](ENGINE.md). It has no version number yet.
2. **Organisation above the squad.** There is one level: squad and side. Platoons and companies, chains of command and orders that take time need a level between them.
3. **Vehicles that take part.** Vehicles are shelter. They have no crew, movement, damage or weapons in the core. That needs a `Mount` next to `Combatant` and more in `Environment`.
4. **Objectives.** There are hold, take and leave for one place. Several places, escorts, time limits and scores are missing.
5. **Roles from files.** Roles and weapons are C++ tables. A game with content of its own wants them as data, like the incident types.
6. **Navigation for open country.** `Environment::move` goes round obstacles by the nearest corner. Large terrain with slopes and vegetation needs a search over a mesh or grid.
7. **More people.** Neighbours are found in a grid, and a fight of 1,000 takes about 9 ms for each second ([measured](../Benchmarks/README.md#people-in-numbers)). Several thousand need plans in turns or several threads.
8. **Health and supply.** `Society` keeps recovery, and `Establishment` equipment; both belong to the city. A second game needs a small store of its own for people, stocks and recovery between missions.
9. **Presentation.** `battle.js` and `terrain.js` need only the fields named there. The camera, figures and effects sit in `observer.js`, which also draws the city, and have to be taken out of it.
10. **Command screen.** `command.js` shows teams, funds and orders and names six kinds of team. The names and kinds have to come from the game.
