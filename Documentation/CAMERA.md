# Cameras, spectator and rendering

The same cameras work in the Living City, Operations Mode, engagements, the sandbox and replays. The Training yard uses the same camera module, without the strategic and cinematic modes. Looking around never gives an order and never changes the city.

## The six cameras

| Key | Camera | What it is for |
|---|---|---|
| 1 | Strategic | Whole districts, with markers for institutions, incidents and units |
| 2 | Tactical | From above, over several units or an engagement. Operations Mode begins with it |
| 3 | Street | At eye height on the ground |
| 4 | Follow | Stays with one person or vehicle |
| 5 | Free | Goes anywhere, up and down as well |
| 6 | Cinematic | Chooses its own pictures: an encounter first, then a scene or an incident, then somebody on the way there, then the city |

"More" opens the older named cameras (Headquarters, Officer, Scene and others) and "On foot".

One camera moves into the next over half a second to one and a half seconds, and rises over the roofs on a long way. Beyond 3 km it cuts. The cinematic camera also cuts between its own pictures.

**Nobody has to stay.** W, A, S or D takes the free camera out of any other one. Tactical goes with the incident, from a side without a tree or wall before it and far enough away to show everybody who takes part, until you move it; then it stays where you put it, also when a new operation begins. G or "Return" goes back to what you have chosen, or else to the incident.

| Keys | |
|---|---|
| W A S D or arrows | Move |
| Q E | Down and up in the Free camera; turn in the Strategic, Tactical and Follow cameras |
| Shift, left Alt | Four times as fast, a quarter as fast |
| `[` `]` | Camera speed, from 0.1 to 12 times |
| Drag, right drag | Look around, move the ground |
| Wheel, Alt and wheel | Closer or farther, field of view from 15° to 100° |
| O | With or without perspective |
| Click, Shift and click | Choose a person, vehicle or incident; add more |
| Double click or F | Follow it |
| T | Whether the Tactical camera goes to new incidents by itself |
| B, Shift and 1 to 9 | Save this view, go to a saved view |
| Space, comma, full stop | Pause and go on, slower, faster |
| H | Display: full, minimal, hidden |
| C | Camera settings |

The settings hold speed, field of view, softness of the movement, mouse speed, whether the camera stops at buildings, the markers, the shadows and the bookmarks. They are kept in the browser, not in the save, so old saves load as before.

The camera has its own clock. It moves at the same pace when the city is paused or runs a hundred times as fast.

## What a spectator sees

- **Selection**: a panel shows the service, status, vehicle, readiness and crew of a unit, or the rank, division, task and condition of a person. "Whole team" chooses everybody of that unit who is near.
- **Markers** for incidents, units and institutions, each of which can be switched off.
- **For debugging**: the road network that the simulation plans on, and the last steps and the direction of everybody near.
- **Displays**: "minimal" keeps the clock, the speeds and the six cameras. "Hidden" leaves nothing but the picture; after a moment the mouse pointer goes too. H or Esc brings the display back.

## How it is built

| File in `Tools/command_centre/static` | |
|---|---|
| `viewpoint.js` | The camera: input and time in, place and direction out. No page, no drawing, no simulation. Made to be used elsewhere |
| `spectator.js` | Selection, panel, markers, bookmarks, displays and the settings panel |
| `crowd.js` | People far away, drawn as copies |
| `scale.js` | What a house hides, and the coarser picture for slow computers |
| `observer.js`, `physical/yard.js` | Use the four above. The cameras that find their own way are still the ones that were there before |

## Rendering

| | Low | Medium | High | Ultra |
|---|---|---|---|---|
| People with a skeleton of their own, at most | 14 | 45 | 110 | 160 |
| Of these in the finest model, at most | none | 16 | 8, others near by in the middle one | 20, others near by in the middle one |
| Light people beyond that, at most | 120 | 250 | 400 | 500 |
| Light people and light moving vehicles from | 40 m | 55 m | 75 m | 110 m |
| Shadow map | off | 2048 | 4096 | 4096 |
| Pixel ratio, at most | 1 | 1.25 | 1.5 | 2 |
| Ambient occlusion and glow | no | no | yes | yes |

- **Level of detail.** People have three models with a skeleton and then a light one of about 2,000 triangles. Vehicles change to their lightest model far away.
- **Copies.** All light people who wear the same model are one draw call. Their poses are made once from the same clips and read from a table on the graphics card. Parked vehicles and the trees, lamps and houses of the town were drawn as copies before.
- **What cannot be seen.** People and vehicles outside the picture or behind a house are neither drawn nor moved on. The houses themselves are left out only when they are outside the picture, not when another house hides them.
- **Animation** far away is worked out in every second, third or fifth picture. This was there before.
- **Textures** come in three sizes with the three models (1024, 512 and 256 pixels at most), also as before. New: the parts of one figure share a skeleton, and what a figure had on the graphics card is given back when it leaves. Before, each of its parts kept its own skeleton texture, and none was ever given back.
- **Shadows** can be set apart from the detail: off, soft or sharp.
- **Slow computers.** After three seconds below about 45 pictures a second the picture is drawn with 85, 70 and then 58% of its pixels, and at last without ambient occlusion and glow. If that does not help, it goes back. It can be switched off.

None of this reaches the simulation. It runs in a process of its own, and whoever is not drawn goes on living there. The browser test compares the state of the paused city before and after all of the above, and the C++ core was not touched.

## Measurements

The same saved city (Town12, day 2, noon), the same street and the same camera, in High detail. The people are placed in front of the camera by the test, so that every run shows the same ones; the rest is the real city. Each number is the mean of two runs, and the versions took turns.

| People | | Work of the page per picture | Draw calls | Triangles | Textures | Memory of the page |
|---|---|---|---|---|---|---|
| 10 | before | 8 ms | 595 | 2.7 M | 306 | 430 MiB |
| | after | 7 ms | 582 | 2.7 M | 217 | 420 MiB |
| 25 | before | 10 ms | 666 | 2.7 M | 468 | 530 MiB |
| | after | 8 ms | 645 | 2.9 M | 283 | 540 MiB |
| 50 | before | 16 ms | 904 | 3.2 M | 762 | 863 MiB |
| | after | 11 ms | 816 | 3.2 M | 403 | 792 MiB |
| 100 | before | 28 ms | 1,400 | 4.8 M | 1,258 | 986 MiB |
| | after | 17 ms | 1,103 | 3.9 M | 589 | 1,049 MiB |
| 250 | before (only 110 shown) | 36 ms | 1,758 | 6.2 M | 2,180 | 1,159 MiB |
| | after | 30 ms | 1,631 | 4.7 M | 764 | 1,145 MiB |

- **With 100 people** the page does 40% less work per picture and sends 19% fewer triangles. With 250 it shows all of them, where it stopped at 110 before, with 24% fewer triangles. With 10 to 50 people little changes: there the town itself is most of the picture.
- **Simulation**: one simulated hour took 102 and 110 ms before and 102 and 98 ms after; an answer about the people near took about 4 ms in all runs. It is the same program.
- **Camera**: the picture after a key is pressed already shows the movement, before and after.
- **These are not frame rates of a graphics card.** The build computer has none, and its software renderer needs one to three seconds for such a picture (2.9/2.6 s before and 2.2/2.2 s after with 250 people; with 10 people it varied from 0.6 to 1.8 s without a pattern). The work of the page, the draw calls and the triangles do not depend on that. How many pictures a second a real card reaches has still to be measured:

```bash
node Benchmarks/spectator.mjs --name my-machine --gpu --detail high
```

The raw results are in `Benchmarks/results/spectator-cloud-swiftshader.json`.

## Libraries that were looked at

Looked at in December 2026, with the source of each. None was added: what they do is either here already or does not fit.

| Project | Licence | Here already | Result |
|---|---|---|---|
| [three.js](https://github.com/mrdoob/three.js) | MIT | Yes, release 188, the newest at the time | Kept. The new code uses its instancing, skinning and cameras |
| [camera-controls](https://github.com/yomotsu/camera-controls) 3.1.2 | MIT | No | Not added. It turns around a place and softens the movement, in 63 KB. It has no keyboard movement and no free or street camera, so a second system would have been needed beside it. `viewpoint.js` is smaller, does both, and can be tested without a page |
| [recastnavigation](https://github.com/recastnavigation/recastnavigation) | zlib | No | Not added. The core has its own routes for roads, pavements and rooms. A second one would change what happens in existing saves and would add 0.9 MB to the page, without a fault that it would repair |
| [Poly Haven Public API](https://github.com/Poly-Haven/Public-API) | Assets CC0, server code AGPL | No | Not used. The AGPL code must not come into this repository, and the service could not be reached from the build computer. CC0 files could be added one by one through the asset registry |
| [ai-game-assets](https://github.com/syuhei176/ai-game-assets) | CC0 according to its readme, without a licence file | No | Not used. Eight models of few polygons, far from the style of this game |

## Limits

- Frame rates on a graphics card have not been measured. See the note under the measurements.
- Without perspective the picture is cut where the camera stands, so in Tactical a high house right before it is shown open. It looks down at 34° or steeper.
- "Stop at buildings" is on at first and can be switched off. The Tactical and Follow cameras then move softly out of a house, so part of its wall can be seen for a moment. The place that the Tactical camera looks at passes over houses that are lower than the camera and along higher ones. All of this goes by the plan and the number of floors of a house, not by its exact shape. Trees, poles and vehicles do not stop the camera.
- In a building the view stays the one with the walls cut away. Moving takes the camera out above the roof.
- People and vehicles are known within 700 m of the middle of the picture. In the Strategic camera, units and incidents are shown everywhere, but the residents only there.
- Light people cast no shadow and show no equipment that is not part of their model. Whoever takes part in a fight stays a full figure as long as there is room.
- The markers can lie over a house that hides the unit. That is meant: they show where somebody is.
- The road network for debugging shows the roads. The ways inside buildings are not drawn.
- Recordings of encounters hold only what was near the encounter. The free camera can leave that place, but nothing moves there.
