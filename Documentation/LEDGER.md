# Implementation and verification ledger

What the architectural overhaul asks for, what exists, and what shows it. "Done" means that the code runs in the one simulation and a check in this repository verifies it. Anything less is marked as such. Update this page in the change that alters a row.

## Final alpha: phases

Implemented means that the code runs in the one simulation. Verified names what was actually run. State of this page: the commit that last changed it.

| Phase | Implemented | Verified by | Missing |
|---|---|---|---|
| 1 Consolidation | All branches except the raw data branch `assets/town12-source` are contained. Integrated history kept | All C++ groups, Python and Node suites, reference hashes unchanged for the older scenarios | RC2 Response Plus, RC2 Menge Crowds and the road recovery tool are in no branch, so they could not be integrated. The same needs were met with new code: `Events/Care.cpp`, `Physics/Crowd.cpp` and the Town12 conversion described in [MAPS.md](MAPS.md) |
| 2 Town12 | Roads, 7,544 buildings, terrain, plants, street furniture, materials, streaming and three levels of detail. Neither Docker nor CARLA is needed to play | `map.*`, `town.test.mjs`, screenshots; 96 % of random lane points have a road triangle, 98 % of those within 25 mm | Frame rate on a graphics card |
| 3 Characters | Meetings, police contact, detention, escort, custody, casualties, ambulance rides, lasting injuries, death ([SOCIETY.md](SOCIETY.md)) | `society.contact` and `society.sanity` second by second; screenshots of an interview, an arrest, treatment and a meeting, at low, medium and high detail | People have no rooms inside buildings. Officers' equipment and uniforms have not been audited again |
| 4 Assemblies | Individuals who come, stay, march, avoid each other, leave; unlawful acts belong to a person | `society.crowd`, `society.assembly`; screenshots of a rally and a march | At most 120 people for each assembly. The solver was measured to 256 |
| 5 Crime and emergencies | Twelve kinds of offence, reports that may never come, cases with clues that can be wrong, groups, assessments | `society.crime` | Fires, collisions, armed and storm incidents still come from rates, not from a person's decision. How many crews go is now the judgement of the lead agency (`society.judgement`); which service a call needs still follows its definition |
| 6 Minister | Briefing with reported crime, cases, custody, force, casualties, assemblies and assessments; boards, budget, policy, oversight | `test_command_centre.py`, `browser.mjs`; `society.crime` checks that the briefing holds no hidden fact | The minister sees no name of a suspect, on purpose |
| 7 Performance | Three graphics settings; population by `--civilians`; the observer names the physics backend in use | Table below | Native Jolt has not been measured in Town12. No real graphics card was available |
| 8 Alpha week | Town12 with seed 7, no command given | `test_alpha_playthrough.py`: a week over the player's own interface, twice from a save in the middle, and again with other decisions | Nobody has yet played the installed package by hand on Windows |

## Advanced autonomous policing: steps

Done in the order that was asked for. A step that is not in this table has not been started.

| Step | Implemented | Verified by | Missing |
|---|---|---|---|
| 1 Law and jurisdiction | Four Acts as data that the engine reads ([LEGISLATION.md](LEGISLATION.md)): who may lead, assistance, joint cases, transfers, shared assessments, limits of detention and dispersal, emergencies with an end, breaches that may stay undiscovered. The Federal Police no longer lead ordinary crime in the Parliament Quarter | `society.law`, `society.emergency` | Courts are one decision by a magistrate or prosecutor. There is no appeal |
| 2a Planned arrests | An operation belongs to a case: application, magistrate, commander, assessment of risk, crews that exist, briefing, journey, the door, search, result. It can be refused, postponed, overtaken, sent to a wrong address or meet nobody ([POLICE_OPERATIONS.md](POLICE_OPERATIONS.md)) | `society.operation`: four towns for 16 days, with a save at the door | The search is seen in the view inside, not from the street |
| 2b Tactical behaviour | Crews place themselves around the house, talk, wait, go in or leave. An armed person may attack from up to 60 m if they can see their target, hide, and try again. Officers seek cover that exists on the map, spread out, and from three on follow one of them, whose advice a frightened or stubborn officer may ignore | `society.tactics`: six towns with a forced worst case. `society.standoff`: nine towns | Rare in ordinary play: 4 attacks from a distance in about 114 simulated days. No specialised team moves as a team |
| 3 Interiors | Rooms, furniture, doors and stairs for all 7,544 buildings, officers, detained persons and patients in the room that fits what they do, a view inside in the observer ([INTERIORS.md](INTERIORS.md)) | `society.interior`: every plan of Town12, and people followed through shifts | No walking in on foot, no physical collision inside, no vehicles in the garage |
| 4 Crime and security threats | Groups that last, with money, weapons, recruits and leavers; trade in weapons, attacks on computers, sabotage that may pass for a failure, threats against office holders, foreign influence, border violations, homicide cases, contradictory assessments ([SOCIETY.md](SOCIETY.md)). Theft, burglary, vehicle theft, robbery, assault, fraud, extortion, smuggling, vandalism, missing persons and false reports existed already | `society.plots`: six towns for 30 days with a save during an attack on computers; `society.crime` | No incidents at sea in Town12, which has no coast. Groups do not fight each other |

### Town12, headless, one core of a shared four-core cloud machine

| Residents simulated | Seconds for one day | Times real time | Peak memory | Save | Load |
|---:|---:|---:|---:|---:|---:|
| 500 | 0.42 | 205,000 | 139 MiB | 6.8 MiB | 0.11 s |
| 3,000 | 0.63 | 137,000 | 182 MiB | 8.9 MiB | 0.16 s |
| 10,000 | 1.23 | 70,000 | 305 MiB | 14.8 MiB | 0.28 s |
| 25,000 | 2.34 | 37,000 | 563 MiB | 27.3 MiB | 0.57 s |
| 50,000 | 4.28 | 20,000 | 995 MiB | 48.7 MiB | 0.97 s |

`metrosim bench --scenario Simulation/Data/town12.json --seed 7`, the mean of two days up to 10,000 residents and one day above. One run each. Drawing is not included: only a software renderer was available, and its frame rate says nothing about a graphics card.

## Milestones

| | Milestone | Status |
|---|---|---|
| A | Integration | Done. All feature branches joined. [CI run of 5e9577a](https://github.com/Tophacks/Metropolitan-Security-Simulator/actions/runs/51840045590): GCC, Clang, MSVC, sanitizers, assets, models, browser physics and Windows installer passed |
| B | Persistent district | Core and observer done; see the gaps below |
| C | Autonomous physical world | Experimental: signals, directed-road release reservations, longitudinal following, stage-settled mileage and directional obstruction costs run in the core. Geometric collision response, connector spillback and physical obstacle avoidance are open. Do not merge without resolving the outstanding regression gates. |
| D | Institutional integration | Partly. Chiefs manage money, people, divisions and purchases; in the older scenarios the number of crews still follows a formula, in Town12 it is judged |
| E | Metropolitan expansion | Town12 runs with 500 to 50,000 residents; see the table above |
| F | Desktop release | Installer is built and installed silently in CI. It has not been tried by hand on a Windows desktop |

## Acceptance tests

| # | Test | Status | Evidence |
|---|---|---|---|
| 1 | A resident drives to work, parks, returns | Done | `world.commute`: door, car, space, door and back, for every driver of a working day |
| 2 | One vehicle for the whole journey | Done | `world.commute`; no vehicle appears or vanishes through travel |
| 3 | An officer's shift | Done | `world.shift`: home, station, equipment, vehicle, station, home |
| 4 | Parked vehicles stay | Done | `world.commute`, `world.observers` |
| 5 | Stationary vehicles affect traffic | **Partly** | Parked spaces exclude other vehicles; unparked land vehicles stopped in a lane now add directional travel costs and can trigger rerouting at road admission (`world.obstructions`). Geometric avoidance and collisions are still open |
| 6 | Collision damage persists | Done | Vehicles collide on the road and rest where they stop, with dents and hurt occupants, until a recovery truck takes them (`emergency.crashes`, `emergency.impacts`; `world.breakdown`) |
| 7 | Injuries persist and matter | Done in Town12 | Officers: `establishment.contacts`. Residents wait, are treated, ride to hospital, may keep a lasting injury or die (`society.contact`). The older scenarios keep their simpler rule |
| 8 | Procurement changes equipment and vehicles | Partly | Equipment: `establishment.procurement`. Delivered vehicles get a bay in the core; no test of its own yet |
| 9 | Decisions produce different outcomes | Done | `simulation.effects_30`, `_90`, `_365`; `establishment.equipment` |
| 10 | Saving and restarting | Done | `world.persistence`: positions, spaces, owners and later history equal, also with cars halfway into a space. `world.migration`: a city saved by the previous version |
| 11 | Fidelity changes nothing | Partly | `world.observers`: any viewer, near or far, gets the same individuals in the same places and changes nothing. The browser's local physics is not yet fed back |
| 12 | Windows and Linux regression tests | Done for A | CI, see above; repeated for every push |

## What B changed

| Requirement | State |
|---|---|
| Vehicles are permanent | Private cars, agency fleets, buses, vans, vessels and recovery trucks are all `Vehicle`s with an owner, a place, condition, trips and a history |
| Parking | Driveways, residents' and staff rows, customer spaces, public car parks, bays, engine houses, garages and kerbs, each for one vehicle. A driver who finds a space taken looks for another |
| Breakdown and recovery | A vehicle that cannot drive stays where it stopped until a recovery truck carries it to its base. It is mended only there |
| People are permanent | Every resident and officer has a name, looks, home and place for life. Officers commute, and a crew can only leave when all of it has arrived |
| View | `entities` gives each viewer the individuals around a point. Observer, on-foot mode and Unreal bridge use nothing else |

## Removed on purpose

| What | Why |
|---|---|
| A patrol car and a hatchback placed beside the player on foot | Demonstration vehicles without an identity. Consequence: nothing can be driven by hand in the city; the training yard still has vehicles |
| Construction workers drawn at building sites | The renderer invented them. Machines and scaffolding remain. Workers return when they are residents with that job |
| Wrecks drawn beside the station | The damaged vehicle itself is shown, where it is |
| People and cars chosen by `id % n` in the views | Replaced by the looks and the vehicle of the individual |

## Changed tests

| Test | Change | Reason |
|---|---|---|
| `society.contact` | Injured officers are followed as well as injured residents; an arrest may begin with a pursuit instead of an approach | Officers can now be hurt in this city, and people leave through the back. The limit on speed is unchanged |
| `society.entry` | The prepared residents lose their nerve once officers are inside | So that some of them run; the checks are the same |
| `society.inquiry` | Four towns of each kind instead of two | Officers cleared wrongly are rare, and two towns can have none; the checks are the same |
| `society.replay` | Four towns instead of two | Fewer group fights last long enough now that the police are called earlier; the checks are the same |
| `simulation.save`, `test_command_centre` | Save version 3 is now 4 | The format changed; the checks are the same |
| `establishment.equipment` | Mean over four cities instead of one city, same margin of 0.1; each city must also show the effect | The gap in one city varies from 0.09 to 0.19. Over 12 seeds it is 0.129 before and 0.128 after this change, above 0.1 in 10 of 12 both times |
| `simulation.careers` | Follows every patrol recruit of two years instead of the first one; the same conditions for each | The one recruit resigned. Resignations as a whole are unchanged: 93 against 90 in eight cities over two years |
| `simulation.effects_90` | Twelve cities instead of four, all conditions and margins as before | Public confidence after 90 days differs by up to 0.25 between cities; its mean gain is 0.029 before and 0.026 after this change |
| `society.standoff` | Nine towns instead of three, the numbers asked for are three times as high, "more give up than meet force" as before. The save is taken after nine seconds or later, not only at exactly nine | Three towns have about 25 standoffs, which is chance. Ten towns had 52 of 97 give up before and 47 of 92 after this change |
| `society.scene` | Two towns instead of one, twice the numbers | The one town had a quiet day with four calls. Before, the test did not see that paramedics could stand in a parked car; that is mended |
| `society.assembly`, `society.acceptance` | Four towns instead of two, and four instead of three; the same conditions | Marches happen in about one assembly in eight and federal cases in four towns of five; the few towns could have none by chance. Measured in 20 towns before and after |
| `society.tactics` | Kinds of ending are counted over all encounters instead of those of the first day; three kinds as before | Ten encounters were too few to say anything about variety |
| `society.encounter` | Whoever is handed to an ambulance crew was wounded or fell, instead of only fell | A wounded person can give up while standing |
| `society.plots` | One victim in every town is beyond help from the start | Without that a homicide is a matter of luck: none in ten towns, before and after this change |
| `society.plots` | Twelve towns instead of nine; all conditions as before | More than five calls had to come in while a control room was out. Nine towns had 11 such failures and five calls, which is chance |
| `society.firearms` | Looks every second also while a crew is at a call | A standoff could begin and end between two looks |

`simulation.effects_365` was not changed. It failed twice during this work. The first time its claim that able leaders save money in every city turned out to hold for the four seeds tested but only for 8 of 12 before. Weak leaders now also misspend money, which the overhaul asks for; it holds in 10 of 12, on average by 122,000. The second time it pointed to a real fault: a vehicle that came home after the shift change stood unused for the next eight hours. Members left without a vehicle now take it over.

## Armed encounters

| What | State | Evidence |
|---|---|---|
| Firearms are objects | Drawn, loaded, reloaded, put away; every round ends somewhere | `society.firearms` |
| Groups fight, tire and make peace | Between groups of residents, over days; some neighbours move away | `society.factions` |
| Cover and movement | Officers choose a vehicle to stand behind, draw within 45 m, and take turns to move when there are two or more | `society.tactics`, seen in the observer |
| Restraint | Cover and a team on its way both make an officer less ready to use force, unless others are in danger | `Intelligence/Threat.cpp` |
| Holding a weapon | Both hands close on the weapon by its kind and by what the person does: aimed, low, walking, running, kneeling, reloading. What is not in use hangs in the holster or on the back | `Tests/models/grip.test.mjs` on the exported characters; seen from three sides |
| Leading and formations | From three officers on, one leads: tells the others to move up, spread out, take cover, go in or fall back. They hear it a second or more later and still decide for themselves. On the way they walk in a line, column, staggered or spread, by the room there is; the leader waits for whoever falls behind. If the leader is hurt another one takes over | `Events/Formation.cpp`; `society.standoff` |
| Moving while aiming | Officers with a weapon in the hand keep looking at the person and walk sideways or backwards; the hips turn, chest and weapon do not. In the street only | `Tests/models/grip.test.mjs` |
| Tactical camera | From above; a wedge shows which way everybody with a weapon in the hand looks | Seen in the observer |
| Recordings | The last 12 encounters, at most 32 MiB; not saved, no effect on the city. While it goes on in a building they show the room and who is in it | `society.replay`, `society.indoors` |
| Nobody in a wall, a car or somebody else | People walk around each other and around cars, and nobody is sent to a place that is taken | `society.apart` |
| Encounters in rooms | Officers hold at the door of the room, other crews come in, casualties are treated where they lie, and everybody walks in and out through the building or climbs out of a window | `society.indoors`, `society.entry` |
| Ways on foot | People walk round the corners of the houses instead of only along streets; whoever is hurt is left behind for the ambulance; main doors that opened onto the next house are moved to a free wall | `society.contact`, `society.apart`, `society.indoors`, `map.layout` |
| Mood of a new city | `--tension 0..1`, or Load, New city in the dashboard | `test_command_centre` |
| How often | Three profiles; none of them makes a lawful assembly violent | `society.profiles` |
| Specialist teams | Negotiators, tactical medics, armoured rescue, and technical support with drones and robots; asked for by officers, granted or refused by the services | `society.specialists`, `Events/Specialists.cpp` |
| Poses pass into each other | Aiming, kneeling, being hurt, giving up; figures far away or out of view move less often | `Tests/physical/encounter.test.mjs`; seen in the observer |
| The incident camera | Looks for a free side past walls, trees and vehicles from which most of those who take part can be seen | Seen in the observer |

Not there: officers who use anything but vehicles as cover.

## Known gaps

- Bus and van drivers and the passengers of buses are not shown as occupants.
- Officers' injuries are kept with the officer's service record and not yet in the same place as residents' health.
- Residents enter buildings but there are no rooms inside.
- Traffic has deterministic signal phases, time-based release reservations and, in the experimental lane-motion branch, stop/wait trajectories and longitudinal spacing for land-road network stretches. Depart/arrive/direct movements, queue spillback through connectors, collision response and geometric obstacle avoidance remain open. Stationary lane obstructions now affect road admission and routing in the experimental v9 branch. Signal heads now reflect the authoritative traffic phase in the 3D observer (see follow-up below). A cancelled journey can leave its reserved slot unused; the reservation expires in simulation time.
- Workers at building sites are numbers, not people.

## Milestone C — traffic-control trial

- Signalised junctions are those with at least three street/arterial approaches and an arterial. Two alternating axes receive 17 seconds of green in a 40-second cycle, with fixed node-specific offsets and clearance intervals.
- A driver entering a network edge reserves a release time, at least three seconds after the preceding reservation on that directed edge. Road and signal reservations are independent of the renderer; boats and walking/transit movers do not reserve road slots. The trip interpolates through its extra time (it does not yet brake and wait at an exact stop line).
- Control is constant work per traversed edge apart from inspection of the destination node's incident edges. No global per-frame vehicle scan or new dependency was added.
- Save format 5 records those reservations. Version 4 trips complete their old assigned stretches; a migration seeds the directed-road release clocks from active land drivers. Old saves are not replayed under the changed rules. The existing 1–3 migrations remain supported.
- Static and current-phase signal data are exposed in the map and state APIs. The 3D observer does not yet draw working lights.
- Fixed a turnout race identified by the existing continuity test: a scheduled officer movement check must not send an already-boarded crew back to the station while its vehicle waits to depart.
- `world.traffic` checks signal timing, ordering, non-road exclusion, real district journeys, phase readouts and deterministic continuation after loading. All nine world test groups passed locally (GCC 14.2); the new group recorded 47,211 checks, including 6,745 delayed observations out of 11,880 driver observations. These observations repeat individual drivers over time, not unique trips.
- A real version 4 save generated by the previous binary loaded at the same simulated time with identical vehicles, civilians and people. The new save recorded version 5 and its migration source.
- Full local regression: 24/25 simulation groups, 9/9 world groups, 12/12 establishment groups, the engine-free bridge test linked against the core, and 40/40 Node physical tests passed. CMake, the actual Unreal build, Windows installer, graphical browser and GPU were not exercised on this host.
- **Regression still open:** the existing `simulation.careers` training-policy test fails on seed 15 (skill gain 0.00953, required >0.01). An independent paired experiment over seeds 15–22 found mean skill gain 0.01828 before and 0.00892 after; training improved skill in 8/8 before and 6/8 after, and spending fell rather than rose in one after-case. Do not weaken the original acceptance condition or declare the trial ready. Full effect on longer-term institutions needs investigation. No career-test threshold was modified.

## Milestone C — follow-up: policy correction and traffic signal display

- The traffic trial exposed a latent career-policy problem: chiefs evaluated optional training based on need, traits and financial stress, but without accounting for the effective training mandate. A lower-investment agency could therefore run more extra courses than a higher-investment agency. Courses now also consider the effective mandate (a smooth 0.5–1.5 multiplier, neutral at 0.5 investment) and whether the agency can afford them. Chiefs retain discretion.
- Spending on community outreach, recruitment drives and joint operations was incorrectly booked as training. These have separate cumulative accounts, exposed in both agency finance APIs and the command centre. Save format 6 preserves the undifferentiated historical total in a legacy ledger rather than inventing classifications; previous traffic release clocks are untouched.
- Paired 360-day experiment, seeds 15–22, same initial scenario and controls as the traffic trial: mean positive skill difference under high vs low training policy is now 0.09063 (8/8 positive and above 0.01), versus 0.01828 in the v4 baseline and 0.00892 in the traffic trial. Corrected training spending increases in all eight pairs. These are simulation-scale outcomes, not calibrated estimates of real officers' learning. Historical training expense figures contain the mixed programme ledger and are not directly comparable to corrected expense figures.
- All 25 simulation, 9 world and 12 establishment test groups and the engine-free bridge test passed locally. No career acceptance threshold changed. The recruitment test originally failed on this follow-up because the vacancy was filled on day 72 but the new chief retired on day 90, starting a second search on day 92. It now verifies a substantive appointment within 90 days from vacancy and, when relevant, a renewed search after a subsequent departure. The corrected test passed with 2,952 checks. No production recruitment rule was changed.
- A real 60-day v5 save from the trial was migrated to v6. Each agency's previous training total was retained exactly in its separate legacy account; every other existing agency field and directed-road traffic reservation was unchanged. The C++ migration test also verifies persistence through another reload.
- The observer now places directional red/green signal heads outside the roadway on regulated approaches. It reads the simulation's current phase, shows both axes red during clearance and extinguishes the display when phase data are missing. Two instanced meshes render all heads; no local timer, traffic control or per-frame vehicle scan was added. Headless HTTP/API verification on the prototype district found 35 junctions, 116 regulated approaches and two instanced meshes. Two new Node tests verify geometry placement, phase changes, clearance, no redundant updates, missing data and disposal. All 42 Node physical tests pass.
- Limitations: the browser GPU rendering itself, Windows, Unreal and the pytest suite were not run here. The observer displays the latest polled phase, not interpolated phases. The reservation-based traffic model still does not provide actual stop-line braking, following distances, physical queue spillback or collision response. These are the next driving-physics work items; no Kinora integration or customer-hardware cap was introduced.

## Milestone C — experimental longitudinal motion (save v7)

- The old release scheduler spread red-light delay across the entire road. New land-road network stretches have immutable, continuous piecewise-linear longitudinal trajectories. A delayed driver cruises, decelerates over a short four-segment approximation, and can remain stationary at the approach end until release. The authoritative C++ position function uses the trajectory; the observer, damage/recovery and interrupted journeys read that same position.
- Each directed road remembers the latest active admission. A following trajectory is clipped against the preceding vehicle's longitudinal envelope, using half their combined lengths plus 2 metres. A fixed headway remains the release rule; the new motion plan does not add simulation ticks or alter the assigned release event. Cancellation repairs a still-active tail if necessary, but reserved slots may expire unused. A plan can be conservative after a predecessor is cancelled, and junction clearance beyond the approach is virtual rather than actual collision geometry.
- Save format 7 includes trajectory knots and edge tail references. Existing v6 and older in-flight journeys finish their legacy linear stretches; the lane tails are recovered using existing releases, and v6 financial ledgers are not moved again. A real v6 save at day 60.34 with 20 active movers was migrated: all pre-existing agency, mover and edge fields remained equal, four lane tails were recovered, and the city ran a further two days. Automated migration checks also compare the old/new position function at the save instant and reloading.
- The original 500-civilian district test (seed 21, 5-second samples) recorded 11,880 network-driver observations, 3,212 stationary observations, 122 in-lane adjacent pairs and zero measured gap violations. The new 2,000-civilian stress test (seed 43, 1-second samples) recorded 68,983 network-driver observations, 20,572 stationary observations, 1,249 in-lane adjacent pairs and zero measured gap violations. These are repeated observations, not unique vehicles. The acceptance tests check actual authoritative positions, not merely the planned distances. Both use quiet scenarios (no generated incidents), and 55 and 292 pairs at connectors/overflow were deliberately excluded from the in-lane spacing claim. Plans observed at most nine knots. They do not solve ingress, oversaturated roads or lane changes.
- Local paired 14-day CLI tests, three alternating repeats: at 2,000 civilians median throughput was 2,025,312 events/s in v6 and 1,642,116 events/s in v7 (about 19% slower; same event count and 39.4 MiB reported peak memory in both). The short 500-civilian measurements differed by about +2.5%, within likely timing noise. These are shared-host CPU measurements, not GPU or laptop guarantees. No hardware cap was added.
- Full regression after the new stress group: 47 of 48 C++ groups and all 42 Node tests passed. The engine-free Unreal bridge also compiled from its actual unity translation unit (MetroSimCore.cpp) and passed. One recruit resigned voluntarily on day 90, sixty days before graduation. The career test now verifies they left without an operational posting, duty or probation, then stops tracking that departed recruit. The original graduation and training-policy criteria remain intact.
- **Still open; do not merge into the last passing traffic branch.** The unchanged `simulation.effects_365` test fails the requirement that strong leaders improve budget in every seed. The four prior v6 strong-minus-weak balance differences were 223067.48, 35647.64, 14148.70, 310058.06; v7 gives -18132.38, -8916.67, 106367.77, 324217.33. The mean remains above 100000, but two seeds are negative. Changed physical positions feed institutional decisions and long-term outcomes; the exact financial causal chain is not yet established. Preserve the acceptance condition.
- The stop/wait planner is not a full vehicle dynamics engine. Curved intersection crossings, bumper-based stop-line geometry, dynamic braking limits, actual collision handling, downstream admission/spillback and stationary obstacles remain unsolved. Browser GPU, Windows, Unreal and pytest have not been exercised. See `Benchmarks/results/lane-motion-v7.json` for numeric evidence.

## Milestone C — distance accounting and budget diagnosis (save v8)

- The previous odometer charged every planned network edge at departure, even when a route was interrupted; it also omitted direct/parking/turning stretches. The odometer and wear now accrue the authoritative longitudinal distance on stage completion or interruption, including those stretches. Waiting in place adds no distance. The displayed odometer is stage-settled rather than continuously updated each frame.
- Save v8 marks new trips as not prepaid; v7 and earlier active trips retain their already-booked historical distance and finish without charging again. Their original odometer figures cannot be reconstructed retrospectively. The breakdown test checks the interrupted distance, preservation of v7 mileage, and no extra distance when stopped.
- The 365-day leadership test was reproduced before and after the odometer change. Outcomes of the financial regression are identical to cent precision in the four paired seeds. A permanent probe and monthly observations are in `Benchmarks/leadership_budget_probe.cpp` and `Benchmarks/results/leadership-budget-v8.csv`.
- The unrestricted balance differences remain -18,132.38, -8,916.68, +106,367.77 and +324,217.33 simulation currency units (strong minus weak). Differences in earmarked accounts are +66,802.35, +153,200.78, +117,567.71 and +28,123.57. Combined cash is therefore higher under the stronger leader in all four seeds (+48,669.97, +144,284.10, +223,935.48, +352,340.90). This is a balance-versus-reserves distinction, not a claim that arbitrary earmarked funds are always available for operating expenses. Fleet spending also varies substantially by seed. The odometer correction does not explain or resolve the budget test.
- The finance API and command centre now expose unrestricted balance, earmarked funds and total cash separately. A read-only test covers a negative balance with positive earmarked funds. **No existing leadership threshold or financial allocation rule has changed. Do not merge this trial while the unrestricted-balance gate fails.** The project owner should decide whether the design objective is spare operating cash or total cash; either way the existing evidence should be retained.
- Local GCC 14.2 regression: 24/25 simulation, 10/10 world, 12/12 establishment groups and engine-free Unreal bridge passed (47/48 overall). The only failing group is the unchanged effects_365. All 42 Node tests passed; the new finance API test passed (320 checks) after the read-only view change. CMake/pytest are unavailable in this container; the C++ suites were built directly with GCC and the JS filename passed node syntax validation. Windows, browser GPU and full Unreal were not run. No hardware cap or Kinora dependency has been added.

## Milestone C — directional stationary-road obstruction costs (save v9)

- The simulation now indexes unparked stationary land vehicles by directed lane, independently of the renderer. Parked spaces, water routes and intersection connectors are excluded. A vehicle is assigned to the nearest lane centre within 1.4 m on an interior stretch. The index is derived from authoritative vehicle locations, updated on departure and placement, and rebuilt on load or creation of another city.
- New road journeys include the directional obstruction cost in their path search; at a junction a journey entering an obstructed stretch can choose a different route. When it keeps that road, admission includes a fictional 20-second delay per indexed stopped vehicle, capped at 120 seconds per stretch. This is a provisional gameplay rule, not calibrated traffic engineering or a hardware limitation. Opposing drivers, walking and water traffic are not charged that direction's cost. Vehicles already advancing through the stretch do not replan.
- Save format 9 stores the delay assigned to each mover. Migration leaves previous releases, trajectories and mileage intact and sets the new delay field to zero. The command-centre state exposes directional counts and its traffic map marks affected roads.
- `world.obstructions` passed 17,784 checks including synthetic directional costs/detours, save/load, index rebuild, city reset and live samples (500 residents, seed 21, 5-second snapshots between 05:00 and 11:00). The sample contained 226 delayed of 12,017 land-driver observations and 81 indexed stops across snapshots; these are repeated observations, not unique vehicles. `world.breakdown` verifies a halted in-lane vehicle enters the index and recovery keeps it consistent. All 11 world groups passed, as did the engine-free bridge and all 42 Node tests. The local HTTP state/static-script smoke test passed.
- This is a routing/admission approximation, not a geometric obstacle solver. It does not move vehicles sideways, brake before an obstacle that appears mid-stretch, close lanes, propagate connector spillback or simulate collisions. Browser rendering, Windows, Unreal and the pytest suite have not been run here. No Kinora dependency or customer-hardware cap was introduced. The experimental branch is not approved for merging.

- Regression snapshot: 43 of 49 C++ groups passed, 1 failed, 5 pending at this recording. The unchanged `simulation.effects_365` group fails two assertions: positive unrestricted-balance difference in every seed and mean improvement above 100,000. The latter is an additional failing assertion versus v8. No threshold was weakened; this branch must stay unmerged. See `Benchmarks/results/obstruction-v9.json` for per-group evidence.

## Milestone C — native Jolt contact geometry (experimental)

The existing browser training yard already uses Jolt WebAssembly. This work
connects native shape casts to the authoritative C++ city rather than adding
another renderer or vehicle world:

- A continuous swept footprint finds the first time of contact with each
  unparked stationary land vehicle on a directed road interior. Contacts include
  permanent vehicle IDs and distances in metres. Long vehicles and rotated
  vehicles use their actual orientation and an approximate class-sized box; a
  vehicle across a centreline can intersect both directions.
- The default dependency-free swept oriented-box calculation uses continuous
  separating axes. The optional native backend uses Jolt 5.3.0 shape casts,
  rebased to the moving vehicle for float precision, and checks against that
  independent reference. The geometry also replaces nearest-centre assignment
  in the stationary-lane index: a rotated vehicle can affect both directions,
  including the subsequent routing and admission cost. The existing 20-second
  per-contact (120-second maximum) approximation is unchanged; no collision
  damage or vehicle motion occurs from the query itself. Save schema 9 remains
  readable; future routes and replay outcomes can differ from v9 due to changed
  occupancy decisions.
- The live command-centre detail API exposes both directions and labels the
  selected backend. Click a road midpoint in the traffic overlay to inspect its
  sedan-width sweep. A sweep is a straight, upright approximation, not a
  vehicle driving model. Parked spaces, moving vehicles, water and connectors
  are not covered. No customer hardware cap or Kinora integration was added.
- The default build and Unreal bridge remain offline-capable. The native
  experimental target pins the upstream MIT-licensed version and retains its
  notice. Validation on native Linux/Windows is recorded independently;
  the native build selects Jolt for the actual index updates and inspection,
  while the offline build uses the reference. The v9 leadership budget
  regression is still a merge blocker.

- Local GCC 14.2 reference backend: all 12 world groups passed, including
  478 clearance checks. The live snapshot recorded 12 directed contact
  observations. All 42 Node tests, the engine-free Unreal bridge and the HTTP
  clearance smoke passed. Seven of eight selected institutional/core groups
  passed; the unchanged `simulation.effects_365` still fails the same two
  unrestricted-budget assertions as the parent. This is not a full regression
  run. On the first native
  [CI](https://github.com/Tophacks/Metropolitan-Security-Simulator/actions/runs/51961721605)
  revision, Linux passed all four groups including 479 native clearance checks;
  Windows failed at link-time due to a /MT versus /MD runtime mismatch. The
  follow-up makes Jolt inherit the project's runtime selection, and uses a
  tighter conservative lateral broad phase to skip distant stops. The
  [second CI run](https://github.com/Tophacks/Metropolitan-Security-Simulator/actions/runs/51962272896)
  passed the targeted suite on both Linux and Windows at commit
  `cfef64d3aa54799669cf94cd88d05c3507454c2c`: native Jolt reported 479
  clearance checks, 17,784 obstruction checks, 27 breakdown checks and a
  passing engine-free Unreal bridge on each runner. The full game and GPU
  renderer were not exercised on Windows.
- The first reference-backend revision was compared with its parent using five
  alternating 14-day runs at each city size (seed 43, shared CPU). Median
  throughput was about 2.3% lower at 500 residents and 18% lower at 2,000, with
  identical event counts and median peak memory in both versions. The
  timings are noisy, and these are not native Jolt or GPU results.
- The optimized reference revision again passed all 12 world groups and the
  API comparison for all 110 edges in a paused district. The API regression
  test is included for future pytest runs; its equivalent was exercised
  directly in this container. Rechecking core, save, migration, determinism and
  the unchanged year-long budget test found four passing groups and the same
  two existing budget failures. Five longer paired
  30-day runs measured 925,539 vs 979,926 events/s at 500 residents and
  865,741 vs 985,891 at 2,000 (optimized vs parent), with identical event
  counts and about 26.5/43 MiB peak resident memory. The 5.6% and 12.2%
  throughput reductions are costs, not speedup claims. Native and GPU
  throughput remain unmeasured.

See `Documentation/NATIVE_PHYSICS.md` for build and acceptance steps and
`Benchmarks/results/native-jolt-clearance.json` for the recorded results.

## How to check

```bash
cmake -S . -B build -G Ninja && ninja -C build && ctest --test-dir build --output-on-failure
```

```bash
python -m pytest Tests && node --test Tests/physical/*.test.mjs
```

```bash
python Tools/command_centre/server.py
```

Then open the 3D observer, choose Person or Vehicle and follow anyone home.

## Vehicles and emergency operations

What exists and how it behaves is in [EMERGENCY.md](EMERGENCY.md). All of it runs in the simulation; the observer only draws it.

| Area | State | Verified by | Missing |
|---|---|---|---|
| Vehicle dynamics | Done | `emergency.dynamics`, `emergency.impacts` with the portable backend and with native Jolt | Ordinary traffic follows closed-form plans within the same limits; only collisions are integrated |
| Driving | Done | `emergency.driving`: no jumps, stops for people on foot, right of way, overtaking | A follower may exceed its own top speed for seconds behind a faster car |
| Seats and doors | Done | `emergency.boarding` | Somebody on the way to a task may cut across a vehicle |
| Scenes | Done | `emergency.scenes`; screenshots | |
| Rescue, fire, floods, collapse | Done | `emergency.scenes`, `emergency.demos_*` | |
| Searches | Done | `emergency.search`: some are suspended without a result | The child is a plain figure |
| Command vehicle, forensic van, rescue truck | Done | asset checks, `emergency.scenes` | |
| Rescue at sea | **Not done** | | Town12 has no water |
| Helicopters | Done later | `aviation.*` | See [AVIATION.md](AVIATION.md). No winch and no pilots to be seen |
| Windows, Unreal | **Not run** in this work | The source list is checked by `test_unreal_sources.py` | A build with MSVC and one in the engine |

## The training yard's bodies in the city and in Operations Mode

What is shared and how is in [PHYSICAL.md](PHYSICAL.md#in-the-city-and-in-operations-mode). The core decides everything that lasts; the observer shows it with the yard's parts.

| Area | State | Verified by | Missing |
|---|---|---|---|
| Falling, lying, getting up | Done outdoors and inside houses | `bodies.test.mjs`, `Tests/command_centre/bodies.mjs` in the city and in an operation | Getting up in the city is only tested without a browser. Above the limit for each level of detail the recorded clips play |
| Keeping figures out of walls and vehicles | Done | `bodies.test.mjs` | Half a metre at most; fallen bodies are not solid |
| Springs, steering, wheels | Done | `chassis.test.mjs`, also against `Fleet.h`; recording of a drive | The core still decides the path; there is no second simulation |
| Crews in their seats | Done | `emergency.occupants`, `Tests/command_centre/bodies.mjs` | Not in the licensed patrol car (painted windows) or in the back of ambulances and buses |
| Injuries and dents caused on foot | Done, in the save and in the replay | `emergency.on_foot`, `Tests/command_centre/bodies.mjs` | Your own injuries and cars are not saved. The small default city has no care for residents, so it refuses injuries |
| Even motion | Done: the picture's clock no longer runs fast and slow once a second | `beat.test.mjs` | |
| Rendering speed | Measured in software only | [Benchmarks](../Benchmarks/README.md#the-four-places-side-by-side) | Nobody has measured a graphics card |

## People in a fight, ways, staging, recordings and the engine library

| Area | State | Verified by | Missing |
|---|---|---|---|
| Duties, aid, pulling to shelter, leaders, squads that join | Done in the one combat core | `combat.core`; 12 cities with 92 fights each, before and after (`Benchmarks/results/behaviour.json`); `bodies.test.mjs` and pictures for the pulling | Danger on the way is not weighed; two services do not plan together |
| Ways on foot | Done | `navigation.onfoot` without a city, `society.onfoot` in Town12, 1,200 journeys beside a search in two levels | Two of 1,200 journeys begin in a closed yard and do not arrive |
| Own workshops, dented vehicles in service | Done | `simulation.*` in `tests.cpp`; patrol cars ready after three days of constant operations: 57 of 150 instead of 4 | |
| Waiting near an incident | Done | `command.staging` | |
| Boats and helicopters without progress | Done | `command.aloft` | |
| Recorded movements | The way to bring them is done | `test_clips.py`, `clips.test.mjs`, `operations.mjs` in a browser, all with recordings made by the tests | **No real Mixamo file was available** |
| Engine library | Done for combat, ways on foot, physics, saves | `test_engine_boundary.py`; equal hashes before and after the move | Command, decisions, rooms and the viewer are still Metropolitan's ([ENGINE.md](ENGINE.md)) |
| Frame rate | **Not measured** | | Nobody has run it with a graphics card |
