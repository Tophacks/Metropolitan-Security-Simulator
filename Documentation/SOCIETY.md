# Residents as characters

In a scenario with `"society": true` (at present Town12) residents are more than traffic. This page says what is simulated, what is
abstract, and where the numbers are guesses. Other scenarios and older saves keep their previous rules.

## What happens

| Subject | What is simulated | Source |
| --- | --- | --- |
| Character | Need, impulse, conscience, civic spirit; fear, anger and joy that fade; friends and enemies; up to eight memories; lasting injuries | `Simulation/World/Society.h` |
| Company | Friends arrange to meet, walk there, face each other and talk. Moods and trust pass between them; a few quarrel | `Events/Society.cpp` |
| Offences | Conditions in a district tempt, a person decides, walks there and acts. Those near may see it, and recognise the offender more or less well | `Events/Society.cpp` |
| Reports | The victim or a witness may call, at once or hours later, or never. Without a call the police know nothing | `Events/Society.cpp` |
| Groups | Small groups plan fraud, extortion and smuggling. One works for an outside power. Agencies form assessments, which can be wrong | `Events/Society.cpp` |
| Dispatch | How many crews go is judged by the lead agency: usual need, preparedness, the chief's nerves and skill in a crisis, free crews, worse calls that wait | `Events/Incidents.cpp` |
| Police contact | One officer and one resident, second by second: approach, talk, then release, or detention, escort to the car and the drive to a station. Some run, and a few get away | `Events/Justice.cpp` |
| Cases | Clues with a strength that point to somebody, rightly or not. Above a threshold set by the chief's integrity, an arrest is planned | `Events/Justice.cpp` |
| Custody | Held for some hours, then released or charged. A court decides weeks later; only its decision is modelled | `Events/Justice.cpp` |
| Casualties | They wait where it happened, get worse if nobody comes, are treated there, and ride in the ambulance to hospital. Some die | `Events/Care.cpp` |
| Assemblies | People come for a cause, stand before a speaker, sometimes march, and go home by their own decision | `Events/Assembly.cpp` |
| Walking in a crowd | Reciprocal collision avoidance between individuals | `Physics/Crowd.cpp` |

## Rules that tests hold

- To take part in an assembly is lawful. Only what one person does is an offence, of that person. An incident of civil disorder can
  arise only when several of those present have each broken the law.
- Nobody can be detained without an offence or a case on file.
- The police and the player never read the true facts. An `Offence` is the truth, a `Case` holds clues.
- The use of force is one of three abstract levels. Whether it was proportionate is judged against how the person really behaved,
  and a complaint opens an inquiry.
- Nobody jumps: during contact, treatment and marches, positions change by walking or running speed.
- A save made during an arrest, an ambulance ride or a march continues exactly like the original.

`ctest -R society` runs them.

## What is abstract or guessed

- Rates and thresholds were tuned until results looked plausible for a fictional city. They are not taken from crime statistics.
- 3,000 residents stand for 450,000, so one simulated offence stands for many.
- How offences are committed is not modelled, only that they happen.
- Interviews are a duration and a result. There is no dialogue text.
- Crowds are limited to 120 people for each assembly.

## Threats, mistakes and accountability

Officers act on what they can see and have been told, never on the state of the world. Walls block their view, reports can be wrong, and
a district's reputation, their memories, training, stress and the culture of their service colour the first impression. They look again
every few seconds: somebody who gives up, or turns out to be unarmed, changes the decision (`Intelligence/Threat.cpp`, `Events/Standoff.cpp`).

What really happened, what each person says about it and what an inquiry finds are stored separately (`Events/Inquiry.cpp`). Inquiries hear
accounts only, so they can clear or blame somebody wrongly or settle nothing. The dashboard shows findings, never the truth. There is no
quota: deliberate misconduct follows from character, strain and culture. Findings affect careers, trust, the agency's leadership and the
government's confidence, which changes the ministry's income.

When a building burns, residents leave after their own hesitation and wait in the street (`Events/Evacuation.cpp`). Hospital patients and
people in custody are not evacuated yet.

## Ordinary police work in the street

`Events/Scene.cpp`. Where somebody has called the police, a person waits for them: the driver of the car, a witness, or the resident nearby who
has time. The crew parks beside the place, walks to the pavement around the parked cars, and the first officer hears that person, which shortens
the work. Between and after such talks the officers look around, examine, write down, use the radio, hold the traffic or search the street,
depending on the kind of incident and on who else is there. Crews on foot patrol walk along the street and talk with people who stand there.
Before the vehicle leaves, everybody walks back to it. All of this is part of the simulated state: it is saved, and it is the same at every speed.
`society.scene` watches it second by second.

Limits: how long the work takes still follows from the crews' skill and number, not from each single task. Officers of the older scenarios do not
do this yet.

## Danger from a distance

`Events/Standoff.cpp`, `Intelligence/Threat.cpp`. An armed person who does not give up may attack from up to 60 m, but only when nothing on the
map stands between them and their target. Afterwards they may hide behind something that exists on the map, and try again or give up; that follows
from their temper and state. A weapon alone never makes an officer fire. Officers who are in danger look for cover, spread out around the place, and
from three officers on the most experienced one leads: they say who talks, who watches and who holds back. Frightened or stubborn officers may act
against that advice, and this is counted. Whether an officer uses force still depends on what that officer believes, and is reviewed afterwards.

`society.tactics` forces the worst case in six towns. In ordinary play it is rare: 4 such attacks in about 114 simulated days.

## Groups and threats to the state

`Events/Threats.cpp`. A group is a set of residents that lasts. It has money from its offences, illegal weapons, influence and a history with the
investigators. People join through friends who are in it, and leave after prison or when their conscience wins. There are local groups, one small
group that works for an outside power, and one that wants to frighten the government.

| What happens | What it changes | How it may come out |
|---|---|---|
| Trade in weapons | Members are more likely to be armed when officers meet them | Rarely reported; mostly by investigators' own enquiries |
| Attack on computers | The control room of a service works by telephone for hours, so crews leave later, and its investigators work at half speed | The service notices |
| Sabotage | A road is damaged and closed | Everybody sees a failure. Whoever leads there may find out that it was done on purpose, or may not |
| Threat against an office holder | The chief is under stress; crews stay to protect the building | Usually reported |
| Foreign influence | Trust falls and anger rises in a district; assessments of the services get worse | Almost only through intelligence |
| Border violation | Money for the group | Rarely reported; the border services lead |

These are federal offences, except weapons. An ordinary offence does not become federal because of where it happened or how serious it is.
Nothing here describes how such an offence is done.

Two services may write contradictory assessments about a district. This happens only when their assessments really differ. A joint review believes one
of them, usually the better founded one, and is sometimes wrong.

If somebody dies of an assault or a robbery, the case becomes a homicide: it has more people, is not closed as early, and is opened again if it
had been given up.

`society.plots` makes the groups as active as possible in twelve towns for thirty days. In ordinary play these things are rare: about one a month for
each kind of threat, and in some months none.

Limits: Town12 has no coast, so there are no incidents at sea there. The older regional scenario has a harbour and marine crews, but not these groups.

## How often things come to a fight

A city has one of three profiles: Realism (the default), Action and High intensity. The profile is chosen for a new city or changed at any time in
the dashboard, with `--profile` or with `tuning.profile` in a scenario; `tuning.profiles` replaces the numbers. It is a setting of the game and not an order of the minister, so
`/api/command` refuses it.

| Raises | Leaves alone |
|---|---|
| How often violent crimes, armed incidents and threats to security happen | What an assembly is and what the law says about it. People may still protest more often, because more happens that they protest against |
| How likely somebody whom the police stop has a weapon | What a weapon leads to: officers judge the person, and most encounters still end without a shot |
| Quarrels between groups: sooner, with reprisals, more people and a second wind | Surrender, arrest, treatment, investigation and complaints |
| How long somebody armed holds out against words, which is the time in which specialists can arrive | Who decides: the services themselves |

`society.profiles` compares the three over the same cities, `ProfileDef` in `World/Scenario.h` has the numbers. A save keeps its profile; a save from before has Realism.

When two groups meet in a livelier city, each side has an aim that follows from its leader, the quarrel, the strength of both and the losses: talk, hold, press or leave.
See [COMBAT.md](COMBAT.md) for what this changes and for the measurements.

## Specialist teams

`Events/Specialists.cpp`. Officers at an encounter, or the control room, can ask for one of four kinds of team. The request travels by radio, the duty officer
decides, and often sees no need. A team exists only if a chief has founded that division, its people are on shift, and its vehicle and equipment are
there. A service without one asks another service whose law allows it. The minister pays for all this through the budget and gives no orders.

| Team | What it changes |
|---|---|
| Crisis negotiation | Its words count for more with somebody who holds out, by the training of who speaks |
| Tactical medical | Goes to a wounded person while others keep watch. Ordinary ambulance crews wait beside their vehicle until it is over |
| Armoured rescue | Fetches somebody who lies in danger and hands them to the medics |
| Technical support | A drone above the street or a small robot in a house. What it sees, the officers know, with the delay of the radio |

Every request is kept with its time, who came, how long it took and how it ended, and is shown in the dashboard. A drone or robot is an item of the
service's stock with an owner, a condition and a price.

Abstract on purpose: there is no tactic in it, only who is there, what they can see and how well they are trained.

The control room also sends negotiators and medics after a call about a weapon, and negotiators and technicians with a planned arrest that its commander thinks dangerous.
How often each team is on duty, comes and helps is in [COMBAT.md](COMBAT.md).

Limits: a team that is not founded or not on shift cannot come, and in Realism there is seldom a reason to ask. The robot is not drawn inside houses.
Negotiators and technical support are asked for at encounters with the police,
not at fights between groups; medics and armoured rescue come to both.
