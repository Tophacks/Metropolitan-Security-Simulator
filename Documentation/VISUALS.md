# How the city looks

An audit of the picture before the visual update, what was changed, what it costs, and what still looks wrong. The simulation was not touched: nothing under `Simulation/` or `Physics/` changed, and the observer still only shows what the core decides.

## Why it looked artificial

Judged from the same saved cities and cameras before and after, in the order of how much each one mattered.

| Cause | Seen as | Now |
|---|---|---|
| One flat sky colour and a uniform fill light | everything equally bright, no sense of time or weather | a sky with sun, haze and clouds that also lights and is mirrored in every surface |
| No light from the surroundings, no contact shadows | people and furniture seemed to float | image-based light, ambient occlusion |
| One face per uniform, four civilians in different colours | a crowd of twins | heads, heights, skin, hair and clothes are mixed; eight civilians |
| Faces and hands from a formula | mask-like up close | anatomy from a public-domain mesh |
| Smooth plastic for every material | cloth, paint, leather and skin looked the same | a weave, roughness and metal for each |
| Vehicles as boxes with bevelled edges | toy cars | curved coachwork, wheel arches, a glasshouse with an interior |
| Pavement and asphalt with one repeating picture | visible tiles to the horizon | wear, stains and repairs that do not repeat |
| Walls without dirt, windows without reflection | models fresh from the box | dust at the foot, streaks below ledges, panes that mirror the sky |
| Night as a darker day | no pools of light | street lamps, headlights, brake lights and beacons light what is near them; streets get wet |
| Walk clips that stalled in mid-step, feet not tied to the ground | gliding | a gait solved from the foot up; a planted foot stays where it is |
| Rooms of plain boxes | an office model | tiles, planks, carpet, plaster, ceiling lamps, windows and full furniture |

## What was kept, improved or made again

| | Decision | Reason |
|---|---|---|
| Simulation, combat, vehicle physics, saves, procurement | kept | not part of the picture |
| Skeleton, clip names, sockets, mounts, asset ids | kept | equipment, grips and physics depend on them |
| Uniform designs, insignia, liveries of the fictional agencies | kept, refitted | they were right; the bodies below them were not |
| Weapons and equipment models | kept | sizes and attachment are tested; only their drawing cost changed |
| Bodies, faces, hands, cloth surfaces | made again | no texture could have saved them |
| Coachwork of cars, vans, truck cabs, ambulance and fire bodies | made again | same |
| Walk, run and sprint | made again | the other clips are blended instead of jumped |
| City map and buildings (Town12) | kept, new surfaces | geography must not change |
| Patrol car (CARLA, CC BY 4.0) | kept | already the best model in the city |
| Armoured vehicles, city bus, support van, boats, helicopters | made again or fitted out, see [FRONTLINE.md](FRONTLINE.md) | windows were painted plates and there was nothing inside |
| Excavator | kept | flat plates suit it |

## Three.js or Unreal

| Improvement | In the observer | In Unreal |
|---|---|---|
| Physically based materials, sky light, one sun with shadows | done | available |
| Ambient occlusion, glow, grading | done, from the depth of the picture | available, and steadier |
| Wet streets with reflections | the sky and lamps are mirrored, not the houses or people | mirrors everything (Lumen or ray tracing) |
| Many lamps with shadows | 4 to 10 lamps without shadows | hundreds |
| Light that scatters in skin, simulated cloth, groomed hair | not practical at 30 to 60 frames | available |

An engine change would bring the lower half of this table. It would also need a graphics card that many players of the preview do not have, a much larger download, and a project that has [never been compiled](UNREAL.md). Nothing in this update stands in its way: the models are ordinary glTF files with physically based materials, and both views read the same simulation. **Recommendation: keep the observer as the product and treat Unreal as an optional second view, to be decided when somebody has run it.**

## Settings

| | Low | Medium | High | Ultra |
|---|---|---|---|---|
| People with a skeleton of their own (more are drawn as [light figures](CAMERA.md#rendering)) | 14 | 45 | 110 | 160 |
| Detailed people within | none | 14 m | 25 m | 45 m |
| Shadow map | none | 2048 | 4096 | 4096 |
| Sky light and reflections | no | yes | yes | sharper |
| Ambient occlusion, glow | no | no | yes | finer |
| Lamps that light the street | none | 4 | 6 | 10 |
| Rain and snow in the air | no | light | full | dense |
| Dust, spray and foam, pieces at most | none | 400 | 900 | 1600 |
| Grass around the camera | none | 18 m | 28 m | 38 m |

Low keeps the plain light of before and is meant for computers without a graphics card.

The cost is measured together with the cameras, by software drawing only: see [CAMERA.md](CAMERA.md#measurements). Frame rates on a graphics card have not been measured.

## Still open in this update

- Comparison pictures of people, before and after from the same cameras, are not in this document yet. Those of vehicles are in [FRONTLINE.md](FRONTLINE.md).
- The soft shadow below standing people can lie up to 0.4 m beside their feet.
- Injuries, marks and sounds of a hit are in and have tests, but have not been looked at indoors or with blood switched off.
- Wet pavement can show a hard blue spot beside a beacon, and the underside of some vehicles is too bright.

## What still looks wrong

- **Reflections** show the sky and lamps only. A puddle does not mirror the building behind it, and all windows mirror the same sky.
- **Faces** keep a neutral look except for blinking and talking. Heads can be exchanged only between models of the same build and hat.
- **Cloth** has folds and weave but does not swing. At extreme poses it stretches at the armpit and knee.
- **Hair** is strips of locks and does not move.
- **Stairs**: people change floors where the simulation has them do so; there is no climbing movement.
- **Doors of vehicles** open and close and people sit down into the seat, but hands do not take the handle.
- **People** can still stand half inside a wall or a hedge when the simulation puts them there.
- **The generated regional city** has the new light, people and vehicles; its own buildings are simple.
- **Unreal** has not been run with these models.
