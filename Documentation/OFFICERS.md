# Officers

Every member of an agency is a character who lasts: hired, trained, shaped by what happens to them, and in the end retired, resigned or dismissed. Nobody orders them about. All values are abstract game quantities between 0 and 1, the institutional rules are fictional, and no real procedure is described.

## What an officer is

| | Where |
|---|---|
| Personality (five traits) and craft (communication, de-escalation, awareness, judgement, procedure) | `Officer::traits`, `craft` |
| Fatigue, morale, skill, integrity, rank | `Person`, as before |
| Stress, mood, health | `Officer` |
| Familiarity with five kinds of scene, and the learned worth of five approaches in each | `practice`, `lessons` |
| Up to 16 memories. The weakest fades first | `memories` |
| Trust in up to 12 colleagues, and one supervisor | `bonds`, `supervisor` |
| What they believe about each district, and how old that is | `watch` |
| Career goal, ambition and planned retirement | `goal`, `ambition`, `retireAge` |

The code is in `Intelligence/OfficerCharacter.cpp`, `OfficerDuty.cpp` and `OfficerScenes.cpp`, and in `Simulation/Events/Conduct.cpp`.

## How an officer decides

1. **A two-level state machine** says what is possible. `allowed` and `canEnter` in `Simulation/World/Officer.h` are the whole table. After an incident the only way back to routine work leads through aftercare.
2. **Utilities** say what each possible activity is worth to this person now.
3. **A bounded plan** looks three activities ahead and keeps the four best paths. The plan is followed until something else is clearly better or a call comes in.
4. **Uncertainty.** At a scene the officer holds an estimate of its severity and a doubt about it. Observations are weighed by how reliable they are. Doubt makes assessment worth more, risky approaches worth less, and calls for assistance likelier.

At a scene the officer chooses to assess, talk, follow procedure, be firm or hold. The real effect of each is hidden from them; they learn it from results, from colleagues they trust and from training.

## When things go wrong

Honest **mistakes** and deliberate **misconduct** are different things here. Mistakes come from fatigue, stress and inexperience, and lead to coaching. Misconduct needs an opportunity, and depends on integrity, strain, the agency's culture and the expected chance of being found out.

Nothing is known until somebody notices: a colleague who speaks up, a supervisor, a resident, or the officer's own report. Friendship makes colleagues less likely to speak. A supervisor settles a first minor neglect. The rest goes to one investigation per person, by another agency where possible, which can fail to prove a real case or, rarely, uphold a false one. Sanctions follow a fixed scale from coaching to dismissal, and an earlier sanction counts for two years. The Director sees only what has come to light.

## Important characters

Follow an officer in the dashboard (Agencies, an agency, Officers) to observe them. The experimental developer adviser is disabled in ordinary play. A developer may start the command centre with `--experimental-adviser` to permit bounded advice to followed officers through the dedicated endpoint. At most twelve can be followed. Leaders are officials and take advice as such.

```bash
python3 Tools/command_centre/server.py --experimental-adviser
# In a separate terminal:
python3 Tools/officer_adviser/adviser.py
```

Without options it uses simple built-in rules. `--command "python my_model.py"` asks your own program instead; its input and output are described at the top of the file. Advice moves a score by at most 0.15, lasts a day, and cannot argue for firmness where the rules ask for restraint. It is recorded as a command, so a replay does not need the adviser. No officer needs a language model.

## Officers and the routine of a shift

An agency still runs its shifts as described in [Agencies, careers and leadership](POLICE_OPERATIONS.md): briefing, equipment, a break, casework for detectives and a handover. In between, the officer in charge of a crew chooses. Retirement is personal too, up to the age limit of the agency.

## Older cities

A version 1 save has no such officers. It is converted when loaded and carries on without them until `enable_officers` is ordered (there is a button on the Agencies tab). That order is a recorded command like any other. A converted city cannot be replayed from its beginning. `metrosim run --officers off` starts a new city without individual officers.

## Does it work?

```bash
python3 Benchmarks/evaluate_officers.py --name my-machine
```

This compares the full model with versions that lack one part, on the same seeds. Results are in [Benchmarks](../Benchmarks/README.md#officers).
