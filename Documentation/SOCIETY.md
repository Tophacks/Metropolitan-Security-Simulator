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
