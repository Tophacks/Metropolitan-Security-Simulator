# Combat in the living city

How dangerous encounters come about, who takes part, how to see them, and what is still missing. The mechanics of a single standoff, a fight
between groups and a specialist team are described in [SOCIETY.md](SOCIETY.md). There is one encounter system, in `Simulation/Events`, and everything here is part of it.
Generated operations one after the other are described in [OPERATIONS.md](OPERATIONS.md).
Everything is fictional and abstract: no real organisation, event, tactic or weapon is reproduced.

## Audit

What was found in `desktop-preview` before this work, measured with `metrosim encounters` in six untouched cities for 20 days in each profile.

| Area | State | Finding |
|---|---|---|
| Standoffs, cover, team formations, orders heard late | Implemented | Encounters are few and short: the median in a city was between 45 seconds and a little over four minutes in Action, and at most about three in High intensity |
| Violent crime | Unbalanced | High intensity had 92 violent reports in a week and 13 standoffs: whoever did it had almost always gone when a crew came |
| Fights between groups | Unbalanced | 9 meetings in a week in High intensity and one fight in two weeks. Nobody decided anything for a group, so most meetings ended because everybody's courage ran out |
| Specialist teams | Unbalanced | Technical support was on duty for only 52 to 69% of the time. Its few members fell into the same shifts, and patrol cars were crewed first with them |
| Calls for specialists | Unbalanced | Only officers who already faced the danger asked for them. A team needs four to five minutes, and most encounters were over by then |
| Seeing any of it | Incomplete | Something was visible for 0.5% of the time at most. At 60 times real time a fight is over in two seconds |
| Encounters inside buildings | Unbalanced | Implemented, but they almost never happen: one in 360 city-days |
| Municipal, provincial and federal teams, mutual aid | Implemented | A shared command of several services does not exist; each crew is lent by its own service |
| Communications and logistics units | Unrepresented | |
| Rural districts | Unrepresented | The six districts of Town12 are a centre, homes, government and industry |
| Encounters in cities that a test leaves alone | Untested | The older tests give people weapons and nerve by hand |

## What changed

**Teams that can come at any hour.** Members who join a team on call take the shift in which it has the fewest people. When a service is founded, posts that are left over go to
these teams until each shift can crew its vehicle, and the teams choose their people before the patrol cars do. No service gets more people than before.

**Teams that come in time.** Negotiators and technicians set out together with the crews of a planned arrest that its commander thinks dangerous. After a call about a weapon,
negotiators and tactical medics set out at once. The duty officer can still refuse.

**Groups with a will.** Each side of a meeting has an aim that is looked at again every six seconds: talk, hold, press or leave. It follows from who leads the group and whether they are there,
from the quarrel, the strength of both sides, the losses and the police. Two groups can still part after words, and one can leave together. Only Action and High intensity use it.

**People who stay.** In the livelier profiles some who have used violence are still there when the police come (`lingers` in `ProfileDef`). Realism leaves this at zero.

**The combat observer.** A button in the 3D observer. While it is on, the server slows the clock to real time in the second in which a standoff or a meeting of groups begins, wherever it is,
and gives the chosen speed back 20 seconds after the last one is over. The camera goes there, changes between near and above, and moves on to a graver one. A list shows who takes part and what they do.
Notices appear without it, too, with a button to watch and, afterwards, one for the recording. Looking changes nothing: a test compares the same city with and without it.

## Forces: one description for all of them

`Events/Forces.h`. A patrol crew, a response team, a specialist team, a group and a single person are each a `Force`: what kind, which side, who leads, how many can go on, how many are hurt or gone, and what they are doing.
`forcesIn(simulation, encounter)` works it out from the state and stores nothing, so it needs no new save format. The observer uses it for its list. A later project with other kinds of units
can describe them in the same way and keep the observer, the notices, the recordings and the measurements.

## Before and after

The same six cities, 20 days, per city and week. `python3 Benchmarks/encounters.py` repeats it; the results are in `Benchmarks/results/encounters-*.json`.

| | Realism | Action | High intensity |
|---|---|---|---|
| Violent crimes reported | 12.2 → 11.8 | 45.6 → 47.4 | 91.7 → 86.6 |
| Armed standoffs | 1.2 → 2.0 | 6.1 → 9.7 | 13.0 → 20.2 |
| Meetings of groups | 1.1 → 1.1 | 6.1 → 4.1 | 9.3 → 4.1 |
| Fights between groups | 0 → 0 | 0.2 → 1.4 | 0.6 → 2.2 |
| Shots | 0 → 0.1 | 5.2 → 13.8 | 16.6 → 29.1 |
| People who gave up | 1.6 → 2.7 | 4.3 → 7.1 | 7.9 → 13.2 |
| Response teams that came | 0 → 0 | 2.0 → 3.1 | 5.4 → 7.5 |
| Median length of an encounter in seconds, lowest and highest city | 15–55 → 10–35 | 45–250 → 60–200 | 105–190 → 60–105 |
| Deaths in the city, of any cause | 1.2 → 2.0 | 1.8 → 1.5 | 1.5 → 1.7 |
| Technical support on duty | 52% → 99% | 58% → 94% | 69% → 95% |
| Negotiators who arrived, all cities | 12 → 35 | 54 → 157 | 146 → 304 |
| Tactical medics who arrived | 0 → 8 | 14 → 88 | 37 → 177 |
| Technicians who arrived | 0 → 34 | 12 → 98 | 43 → 198 |

There is more to see, and not because more crime is reported. Groups meet less often than before; a likely reason is that real fights are followed by truces and losses, but this was not tested by itself. Deaths are so few (25 to 35 in 120 days for each profile)
that these differences may be chance.

## Limits

- The typical encounter has become shorter, not longer, so there are more of them but each gives less time to watch and to arrive.
- Armoured rescue seldom arrives in time (39 of 274 requests in High intensity): it is asked for only once somebody lies hurt.
- Encounters indoors remain very rare in the living city (Operations Mode has them), and there are no rural districts.
- There is no shared command of several services, and no communications or logistics unit.
- Groups have no lasting strategy or alliances beyond their quarrels, truces and reprisals.
- There is no setting for how injuries are shown. That belongs to the work on characters and materials.
- Frame rates on a real graphics card have not been measured.
