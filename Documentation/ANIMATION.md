# Movement of people, and how to bring recorded movements

The game's people have a skeleton, 33 movements and a viewer of their own. **No recorded movement of Mixamo, MoCap Online or anybody else is part of the game or of this repository.** What exists is the way to use recordings that you have a licence for: a tool that reads the files and turns them onto the game's skeleton, and a viewer that wears the result. Both are tested with recordings that the tests make themselves. No real Mixamo file was available, so none has been tried.

## Bringing recordings

1. Sign in at [mixamo.com](https://www.mixamo.com) with an Adobe account of your own and read its terms.
2. Choose any character (its size and clothes do not matter) and download the movements below with these settings: **Format** FBX Binary (`.fbx`), **Skin** Without Skin, **Frames per Second** 30, **Keyframe Reduction** none. For walking and running, tick **In Place** if it is offered. Without it the game leaves out the way forward by itself.
3. Put all files into one folder and keep their names.
4. Run, in the folder of the game:

```bash
python Tools/command_centre/clips.py "C:\My movements" --to "%LOCALAPPDATA%\MetropolitanSecurity\town12-saves"
```

In the installed game, `runtime\python.exe` takes the place of `python`. `--check` only says what would be used. The game wears them from its next start. To go back, delete `clips.json` from the folder of the saved cities.

One file is enough to begin with. The game keeps its own movement for everything that is missing.

| Movement of the game | File that is looked for, the first that is there |
|---|---|
| `idle` | Idle · Breathing Idle · Standing Idle |
| `walk` | Walking · Walk · Standard Walk |
| `run` | Running · Run · Standard Run · Jogging |
| `sprint` | Sprint · Fast Run |
| `limp` | Injured Walk · Limping |
| `crouch`, `crouch_walk` | Crouching Idle · Crouch Idle; Crouched Walking · Crouch Walk Forward · Rifle Crouch Walk |
| `talk`, `radio` | Talking · Having A Conversation; Talking On Phone · Radio |
| `sit` | Sitting Idle · Sitting |
| `lie`, `lie_hurt` | Laying Idle · Lying Down; Writhing In Pain |
| `collapse`, `drop_back` | Dying · Falling Forward Death; Falling Back Death · Standing Death Backward 01 |
| `rise_front`, `rise_back` | Getting Up · Stand Up; Getting Up From Back · Standing Up |
| `stagger` | Hit Reaction · Reaction |
| `ready`, `aim` | Rifle Idle; Rifle Aiming Idle |
| `guard`, `strike`, `shove` | Fighting Idle · Standing Block Idle; Punching · Hook Punch; Pushing · Standing Push |
| `jump`, `land`, `dodge` | Jumping Up · Jump; Falling To Landing · Hard Landing; Dodging · Standing Dodge Backward |
| `treat`, `hurt` | Kneeling Idle · Administering Cpr; Wounded Idle · Injured Idle |

These are names that are usual there. The site was not open to the computer this was written on, so some may be called differently. Then give the name yourself: `--names names.json` with, for example, `{"treat": "My kneeling.fbx"}`. GLB files and recordings from other sources work too, if their bones are named like Mixamo's or like the game's.

**Not replaced by recordings:** `work`, `fall`, `drive`, `pulse`, `present` and `shield`, pulling somebody to shelter, carrying a stretcher, and getting in and out of vehicles. They depend on where a hand, a seat or another person is.

**Licence.** `clips.json` is made from somebody else's material. It stays on your computer, next to your saved cities. Do not add it to this repository, and do not pass it on by itself. Whether and how a game may be delivered with it follows from the provider's terms, not from the licence of this repository and not from Frontline's.

## What the tool does

`Tools/command_centre/clips.py` needs nothing but Python. It reads binary FBX 7 and GLB, works out where every bone points in each picture, and makes the bone of the game point the same way. So neither the length of the limbs, nor the pose at rest (arms stretched out or hanging down), nor the direction somebody faces matters. Of the way the hips go, only the height is kept, in proportion to the legs; where somebody is, is decided by the simulation alone. Movements that go round and round are closed over their last six pictures. A file that cannot be used is named with the reason, and the others are still taken.

`static/clips.js` puts the result in the place of the movement of the same name in all levels of detail. A walk or run brings its own pace, so feet still match the ground.

| Test | What it shows |
|---|---|
| `Tests/tools/test_clips.py` | A recording built like Mixamo's (centimetres, other size, facing another way, arms out, joints with axes of their own) gives the known movement within 0.6 degrees for each bone; bad files are refused; the game's own 33 movements come back unchanged |
| `Tests/physical/clips.test.mjs` | Only the recorded bones are replaced; damaged files change nothing |
| `Tests/command_centre/operations.mjs` | In a real browser, everybody in a running operation wears the movement that was brought along |

## How a person is moved

The simulation says where somebody is and what they do. Nothing of the following reaches it.

1. **Movement**, chosen from what the person does and how fast they go, and blended from the last one.
2. **Upper body** over the legs: the stance with a weapon, shield, radio or stretcher is laid over walking and running (`grip.js`).
3. **Feet** are held where they touch the ground (`gait.js`).
4. **Falling** near the camera is a ragdoll (`bodies.js`, the one of the training yard). It starts from the pose on the screen and is held to the place where the simulation says the person lies. Further away a movement is enough. Wounds change the gait, and getting up is a movement of its own (`pose.js`).

## Compared with Frontline

| Frontline | Here |
|---|---|
| `mocap_retarget.gd`: turns of the recording on the rest pose, hips scaled by the legs | the same idea, written anew, with the difference in rest poses taken out by direction |
| `mixamo_clips.gd`: table of files | `WANTED` in `clips.py` |
| `rifle_animation_controller.gd`: eight directions of walking crouched, clips sampled into tables | not taken: the clips it needs are in the bundle that is not free |
| `skinned_ragdoll.gd`: 13 bodies on the skeleton, started from the pose of that moment | there already, with the game's own skeleton ([PHYSICAL.md](PHYSICAL.md)) |
| `assets/infantry/infantry.zip` | never opened |

## Limits

- No picture of a real recording on the game's people exists, for the reason given above. Look at the result before you rely on it: fingers and the grip on weapons are the likeliest to need care.
- There is no movement for walking sideways, and turning on the spot has none of its own.
- Recorded falls are seen only from further away, where no ragdoll is used.
