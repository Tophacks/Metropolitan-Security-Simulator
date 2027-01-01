# The physical layer

A playable, physical version of the browser observer: people with bodies, vehicles that can be driven, and rules for what happens when they meet. It needs a browser and nothing else. No Unreal, no Unity, no build step.

![The training yard](images/physical-yard.jpg)

## Try it

```bash
python3 Tools/command_centre/server.py --yard
```

Open http://127.0.0.1:8710/physical.html. This works on a fresh checkout: without built models it draws plain figures. The page starts as a spectator; **Take control** or `V` puts you in the yard, and `V` again takes you out.

`physical.html?seed=7&people=40&detail=1&play=1` sets the seed, the number of autonomous people, the model detail (0 is best) and whether you start as a player.

For the city, start the server as usual, open the 3D observer and choose **On foot**. You arrive beside the street nearest to the camera, with two parked cars.

![On foot in the city](images/physical-city.jpg)

| Key | |
|---|---|
| `W A S D`, mouse | move or drive, look |
| `Shift`, `Z`, `C` | sprint, walk or jog, crouch |
| `Space`, `Q` | jump (brake in a vehicle), dodge |
| `E` | the interaction on offer: drive, get out, sit, stand up, talk, gate, first aid |
| `F` or click, `R`, `G`, `X` or right button | strike, shove, pulse, guard |

## Three layers

| Layer | Holds | Runs |
|---|---|---|
| **City core** (C++) | who lives here, damage, budgets | on the server, as before |
| **Physical world** (`physical/world.js`) | positions, health, seats, vehicles, moves | 60 fixed ticks per second, seeded, no renderer |
| **Presentation** (`physical/view.js`) | interpolation, poses, feet, ragdolls, effects | once per drawn frame |

Information goes down as copies. `World.frame()` returns plain data, the view blends the last two frames, and nothing the view computes is read back. Ragdolls and foot contact use a second, local physics world of their own. A test runs the same scene with and without a viewer and compares fingerprints.

In the city, the core remains the authority. Up to 45 residents within 70 m get a body that walks after their simulated position, limps when the core has them hurt and lies down when the core says so. See [In the city and in Operations Mode](#in-the-city-and-in-operations-mode) for what travels back.

## In the city and in Operations Mode

The observer uses the yard's parts directly instead of having its own versions. There is still one simulation of every person and vehicle: the core. Everything in this table except the last three rows is only a picture of what the core has decided, and nothing of it is read back.

| Feature | Yard | Living City and Operations Mode | Shared code |
|---|---|---|---|
| Falling | ragdoll, pushed by the blow | the same ragdoll, held to the core's position, starting from the pose on the screen; outdoors and inside houses | `physical/ragdoll.js`, `bodies.js` |
| Getting up | from the back or the front, turning on the way | the same clips and turn, when the core says that they get up | `physical/pose.js`, `bodies.js` |
| Keeping out of things | solid capsule | the picture of a figure is moved out of walls and standing vehicles, half a metre at most; the core's position stays | `bodies.js` |
| Feet and gait | inverse kinematics on any ground | feet planted on the drawn ground, smooth turning and speed, also inside houses and on the stairs there | `gait.js` |
| Springs | Jolt wheels, 1.7 Hz | the same kind of spring for each vehicle, with height, wheelbase and frequency from `Fleet.h`; dives, leans, wheels that follow the road | `chassis.js` |
| Steering and spin of the wheels | Jolt | worked out from the path that the core drives | `chassis.js` |
| Driver and passengers | the driver | whoever the core has in each seat, with both hands on the wheel in front | `physical/pose.js`, `occupants.js` |
| Injuries | zones, limp, treatment | the core's health: limp, clutching, lying, care by a crew | `wounds.js`, `gait.js` |
| Crashes and dents | change of speed | `Simulation/Emergency/Crash.cpp` decides, the observer plays the recorded path | `Physics/DamageModel.h` |
| *On foot:* hurting a resident | injury in the yard's world | added up for 1.2 s, then one `report_injury`; the core makes them a patient and sends a crew | `physical/city.js`, `Care.cpp` |
| *On foot:* hitting a vehicle of the city | dent in the yard's world | `report_physical_damage` for that vehicle; it goes to the workshop | `physical/city.js` |
| *On foot:* hitting a building | none | `report_physical_damage`, as before | `physical/city.js` |

![The same fall in the yard, in the Living City and in an operation](images/bodies.jpg)

*Top: the yard. Middle: a resident of Town12. Bottom: an operation.*

**What the core does with a report.** `report_injury` names a person and a severity from 0 to 1. The core refuses it for somebody who is indoors, who is already cared for, who takes part in an encounter (so a visitor cannot decide a fight), or when it is too slight. Otherwise it is an order like any other: it is in the replay, and its result is in the save.

**What is left out on purpose.** The yard's vehicles are driven by Jolt, those of the city by the core. Running both for the same vehicle would give it two positions, so the city only borrows the springs. Figures who have fallen are not solid for others.

**When there is no room or time.** At most 6, 12 or 20 people (medium, high, ultra) fall with their own limbs at once. Beyond that, in low detail, and faster than 8 times real time, the recorded clips play as before. A body that has come to rest is a fixed pose and costs nothing.

## One rule book for everybody

A controller can only hand over an `Intent`: a direction, a gait, a button. `player.js` makes one from the keyboard, `npc.js` makes one from what a character sees, ten times a second. Both go through `clean()` and then the same `Character` class, which cannot tell them apart.

| File | |
|---|---|
| `physics.js` | the only file that knows the physics library |
| `character.js` | the states of a person: moving, dodging, reeling, down, getting up, seated, treating, talking |
| `combat.js`, `health.js` | moves and damage; injuries and recovery |
| `interactions.js`, `vehicles.js` | what is on offer here; driving, crashes, run-overs |
| `npc.js` | roles: stroll, spar, medic, drive, course, shadow (a city resident) |
| `pose.js`, `ragdoll.js` | blending, inverse kinematics, foot placement; limbs |
| `scenes.js` | the yard and the city as lists of boxes, seats and paths |

## Combat and injuries are fiction

Strike, shove and guard are broad arcade moves, and the pulse is an invented device that knocks people over. Damage, reach and timing are game numbers. Nobody dies. At zero health a person is down until somebody gives first aid, or a second wind comes after 40 seconds. Injuries are kept per body zone and have effects: hurt legs limp and cannot sprint, hurt arms hit softly. Rest heals up to a limit, and the medical post heals completely. Please keep it this way: no real weapons, techniques or medical procedure.

## Animation

Clips come from the same generator as the characters (`CityAssets/core/skeleton.py`). After changing one, export it for the browser:

```bash
python -m CityAssets clips
```

A test fails when the committed export is out of date. At run time clips are blended by speed, then layered with actions on the upper body. A foot that carries weight is held in place and set on the ground below it with two-bone inverse kinematics. When somebody falls, limbs pass to a ragdoll that starts in the current pose, and getting up starts from wherever the ragdoll came to rest.

## Tests and measurements

```bash
node --test "Tests/physical/*.test.mjs"
```

```bash
node Tests/physical/browser.mjs
```

```bash
node Tests/command_centre/bodies.mjs
```

The first needs Node 22 and nothing else. The second plays the yard in a real browser and needs Playwright. The third also needs the built core: it checks falls, saved injuries, crews and blows in the city and in Operations Mode. Results at different numbers of people are in [Benchmarks](../Benchmarks/README.md#physical-layer).

The same scene, seed and input give the same result, and `World.log` replays a session. This is tested in Node on one machine. The game rules use `Math.sin` and similar functions, which browsers may round differently, so do not expect equal results between two different browsers.

## Limits

- Frame rate has only been measured with software rendering. Nobody has measured it on a graphics card yet.
- Feet slide a little when running: 1.3 m/s on average while a foot is down at 3.6 m/s, against 2.5 without the foot lock. Walking feet stay within about 0.01 m/s.
- On foot, buildings are boxes without interiors, and there are no seats or medical post outside the yard. Your own injuries and the two cars you can drive are not saved.
- The licensed patrol car has windows that are painted on, so its crew is not drawn. In the back of ambulances and buses nobody is drawn either.
- Doors do not stop a falling body, and limbs pass through other people.
- City speed is set to real time when you go on foot. If you raise it, residents run after their positions and catch up out of sight.
- Four passenger vehicles can be driven. No gamepad or touch control.
