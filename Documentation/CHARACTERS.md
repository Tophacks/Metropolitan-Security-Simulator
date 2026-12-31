# Characters

How people are made, what was measured, and what still looks wrong. They are clearly people, dressed in clearly different uniforms. They are **not photoreal**.

![The first generator on the left of each pair, today's on the right](../CityAssets/Renders/people_comparison.jpg)

*Left of each pair: the first generator. Right: this one.*

## Making a person

A person is an entry in `CityAssets/Specifications/characters.json` or `uniforms.json`. There is nothing to sculpt and nothing to download: the public-domain base mesh that every body and head starts from is [in the repository](../CityAssets/Base/LICENSE.md).

```json
{"id": "transit_patrol", "name": "Transit Police, patrol uniform", "base": ["person", "transit_police", "patrol"],
 "physique": {"height": 1.74, "weight": 73, "age": 30, "fat": 0.19, "frame": 0.8},
 "face": {"eyes": "brown", "beard": 0.3},
 "outfit": {"top": "shirt", "vest": "hi_vis", "headwear": "cap", "gear": ["belt", "badge", "radio"]},
 "livery": {"skin": "skin_4", "hair": "hair_dark"}}
```

Bases are merged from left to right, then the entry itself. After a change, run `python -m CityAssets registry`, then look at a render.

| Field | Meaning |
|---|---|
| `physique.height`, `weight`, `age` | metres, kilograms, years. The generator adjusts lean tissue until the body weighs what you asked |
| `physique.fat` | share of body weight, for example 0.12 for an athlete and 0.40 for a heavy person |
| `physique.frame` | 0 to 1: from narrow shoulders and wide pelvis to the reverse. `shoulders` and `hips` fine-tune it |
| `face.seed` | picks the face. It defaults to the id, so a face never changes by accident |
| `face.traits` | overrides single features, such as `{"nose_length": 1.2}`. The names are `GENES` in `people/head.py` |
| `face.eyes`, `beard`, `recede`, `makeup` | eye colour, 0 to 2 for stubble to beard, 0 to 1 for a receding hairline, true or false |
| `outfit.top` | `shirt`, `polo`, `tshirt`, `sweater`, `jacket`, `tunic`, `parka`, `coat`, `turnout`, `coverall` |
| `outfit.bottom`, `shoes` | `trousers`, `slacks`, `cargo`, `turnout`, `shorts`; `oxford`, `trainers`, `boots`, `heavy_boots` |
| `outfit.vest` | `duty`, `armour`, `hi_vis`, `life_jacket` |
| `outfit.headwear` | `peaked_cap`, `cap`, `knit_cap`, `beret`, `campaign_hat`, `hard_hat`, `fire_helmet`, `helmet` |
| `outfit.hair` | `crop`, `short`, `swept`, `curly`, `bun`, `bob`, `long`, `ponytail`, `scarf` |
| `outfit.gear` | any of `belt`, `dress_belt`, `badge`, `name`, `radio`, `camera`, `gloves`, `white_gloves`, `gauntlets`, `bag`, `air_tank`, `bands`, `pads`, `lanyard`, `tie`, `medals`, `ribbons`, `cord` |
| `outfit.rank` | `bar:2`, `chevron:3` or `pip:1` |
| `livery` | which finish each role uses. Finishes are in `core/materials.py` |

Any top works with any vest, hat and equipment; a test tries each top with mixed kit.

### Issued equipment

What an officer carries in the simulation is attached to named points on the model: `mounts` in `people/mounts.py`. Every point is measured on the clothes and carries a scale, because armour and helmets are shaped once, on the plain torso in `generators/reference.py`. Issued armour replaces the uniform's own `vest`, and an issued helmet its `headwear`.

## Uniforms

Eight agencies have four uniforms each. Nine specialists (`traffic_officer`, `response_officer` and so on, marked `division`) are dressed for the work of a division instead. All insignia are original and belong to no real agency.

| | Patrol | Administrative | Formal | Emergency response |
|---|---|---|---|---|
| Metropolitan Police | `municipal_officer` | `metropolitan_administrative` | `metropolitan_formal` | `metropolitan_response` |
| Provincial Police | `provincial_officer` | `provincial_administrative` | `provincial_formal` | `provincial_response` |
| Federal Guard | `federal_guard` | `guard_administrative` | `guard_formal` | `guard_response` |
| Federal investigators | `investigative_agent` | `bureau_administrative` | `bureau_formal` | `bureau_response` |
| Marine Police | `marine_patrol` | `marine_administrative` | `marine_formal` | `marine_response` |
| Coast Guard | `coast_guard_patrol` | `coast_guard_administrative` | `coast_guard_formal` | `coast_guard_response` |
| Transit Police | `transit_patrol` | `transit_administrative` | `transit_formal` | `transit_response` |
| Protective Services | `protective_patrol` | `protective_administrative` | `protective_formal` | `protective_response` |

![Patrol](../CityAssets/Renders/people_uniforms_patrol.jpg)
![Administrative](../CityAssets/Renders/people_uniforms_administrative.jpg)
![Formal](../CityAssets/Renders/people_uniforms_formal.jpg)
![Emergency response](../CityAssets/Renders/people_uniforms_response.jpg)

## How it works

Bodies and heads start from one public-domain (CC0) human mesh with its shape targets. Everything worn, the hands, the hair, all colours and all movement are this project's own. Clothing is laid over a distance function of the body with quad grids, so the topology is the same for everybody.

1. `people/base.py` mixes the base mesh for sex, age, muscle and weight. `people/anatomy.py` fits it to the requested height and weight and builds the skeleton. Limb lengths follow Drillis and Contini (1966).
2. `people/head.py` shapes the face from 25 seeded features and adds eyes, teeth and blend shapes. `skin.py` paints colour and pores.
3. `people/cloth.py` wraps clothing around the body with room for the fabric. `hands.py` builds palm, webs, fingers and a bare forearm as one surface and paints its creases. `wardrobe.py`, `limbs.py`, `headgear.py` and `insignia.py` add garments and equipment.
4. Skin weights depend on position alone, so layers of clothing move together. A vertex follows at most four bones.
5. `people/hair.py` traces locks of hair over the head in the direction they are combed. Each lock is a strip with its own strand texture and takes its shading from the head below it, so that hundreds of strips light as one mass. Long locks are pushed out of the neck and shoulders.
6. `blender.py` makes materials, the rig and animation clips, then exports GLB.

Steps 1 to 5 need only NumPy, so CI checks every shape without Blender. The same specification gives the same mesh in every run; CI compares digests.

| Level | Triangles allowed | Face texture | Blend shapes |
|---|---|---|---|
| LOD0 | 90,000 | 1024 px | 37 |
| LOD1 | 34,000 | 512 px | 8 |
| LOD2 | 8,000 | 256 px, eyes painted on | none |

Blend shapes use the common facial-capture names (`jawOpen`, `eyeBlinkLeft`). That set has 52. The 15 missing ones are `tongueOut`, `jawForward`, `mouthClose`, `mouthLeft`, `mouthRight`, and the left and right or upper and lower forms of cheek squint, dimple, press, roll and shrug. The observer plays blinking, and the jaw and brows while somebody talks or argues.

## Held tools

`tool_pickaxe`, `tool_sledgehammer` and `tool_radio` are models of their own, defined in `CityAssets/Specifications/tools.json` and built by `generators/tools.py`. They are not part of any character, so character budgets are unaffected.

Every skeleton has two extra bones, `grip_r` and `grip_l`, in the middle of the closed hand. **Attach a tool to `grip_r` with no offset**: the bone runs along the handle and its Z axis points out of the palm. In a new tool put the origin where the right hand holds it, +Z toward the working end and -Y out of the palm, with a handle 32 mm thick.

| Clip | Holds | How |
|---|---|---|
| `work` | pickaxe or sledgehammer | both arms are solved for each body, so both hands stay on the handle |
| `radio` | radio | the right arm is solved to bring it before the mouth |

A clip does not bring its tool along: the viewer has to attach it. The browser observer does, and `bindings.json` lists the pairs under `held`.

![Tools in use](../CityAssets/Renders/people_tools.jpg)
![Grips](../CityAssets/Renders/people_grips.jpg)

## Compatibility

- The 13 earlier ids are unchanged and still mean the same people.
- The 23 earlier bones keep their names and parents. Thirty finger bones and two grip bones are new.
- Animation clip names, sockets and file names are unchanged.
- Files are larger: about 9 to 13 MB, 2.6 to 3.5 MB and 0.7 to 0.9 MB for the three levels. The full model was 0.6 MB before.
- The light level carries the animation clips too, with every frame of the walk and run, so it is about 2 MB. The browser observer uses it for everyone and swaps in the LOD1 model, or LOD0 at high detail, only near the camera.
- Nothing was checked in Unreal. The import script is unchanged and still has never been run.

## What was measured

`python -m CityAssets people` repeats this for all 41 characters and fails if anything leaves its range. Measured in all seven animation clips, four moments each.

| Check | Accepted | Result |
|---|---|---|
| Limb lengths, as shares of height | near Drillis and Contini (1966) | all in range |
| Chest, waist, hip, neck and limb girths | roughly the 1st to 99th percentile of adults | all in range |
| Weight | within 2% of the request | all in range |
| Volume kept by tops in motion, worst case | 85 to 112% | 92 to 95% |
| Volume kept by trousers in motion, worst case | 85 to 112% | 97 to 98% |
| Stretch of the 99th percentile edge in motion | up to 3.2 times | tops 1.9 to 2.7, trousers 1.9 to 2.3 |
| Area that folds over on itself | up to 3% | up to 1.2% |
| Visible eye, open and in a blink | no limit set | 108 to 176 mm² open, 0 closed |
| Slivers, that is very thin triangles | no limit set | up to 0.5% of triangles |
| Faces without area, broken weights, wrong winding | none | none |

This caught a real fault: on wide trousers the inseam belonged to both legs and stretched ten times when walking. Looking at the renders caught three more that the numbers had missed: trouser hems that closed to a point, a skull standing out of the beret, and the foot of the neck showing through the upper back of most tops. Each now has a test.

A later close look at the hands found one more: palms faced away from the body, which is a left hand on a right arm. That is corrected and has a test too. Other tests check that each hand is one closed surface, and that in every hand pose no finger sinks more than 2 mm into another or into the palm.

Limits of these checks:

- The ranges catch implausible bodies. They do not prove a likeness to any real population, and nobody with anatomical training has reviewed the result.
- Volume and stretch are measured on clothing and skin separately. Only hats and necklines are tested for one layer passing through another.

![Body variation, in a plain base layer](../CityAssets/Renders/people_bodies.jpg)
![Backs](../CityAssets/Renders/people_backs.jpg)
![Movement](../CityAssets/Renders/animations.jpg)

## What still looks wrong

Judged from the renders on this page.

**Faces**
- They read as people up close, and as game characters in a portrait. Skin is still too even, and at rest the face is neutral.
- Faces are related: every seed varies the same 25 features of one underlying head.
- Age is mostly wrinkles, colour and hair. Sagging is slight.
- On pale skin a faint greenish tint is left at the corners of the mouth in some expressions. It comes from light scattering in the renderer, not from the texture.

![Faces and hair](../CityAssets/Renders/people_faces.jpg)
![Portraits](../CityAssets/Renders/people_portraits.jpg)
![Expressions](../CityAssets/Renders/people_expressions.jpg)

**Hair**
- Hair is flat strips over a solid layer. Up close the strips can be told apart, short hair looks a little like leaves or feathers, and fringes end in a straight line.
- The parting is too wide and shows the layer below it, most of all on grey hair. The middle level of detail has about a quarter of the locks and looks coarser.
- The far level has no strands at all, only the solid layer.
- It does not move, apart from following the head and upper back. Other engines need a two-sided hair shader that does not reverse the shading on the back of a strip, or some locks turn black. The renders and the browser observer do this.

**Hands**
- Up close they look like good game models, not like skin. Knuckles, veins and creases are mostly painted, so they stay the same when a hand closes, and the fingers are a little too even and tube-like.
- Every hand has the same proportions, scaled by height and build, with the same palm lines. Nails are plain plates without a cuticle.
- Clips use a relaxed hand, a loose fist, a grip and a raised hand for the radio. The grip is shaped for a 32 mm handle on an average hand; on small and large hands, and in gloves, fingers sink into it or stand off by a few millimetres.
- Fingers move with the clip as a group. The far level has no painted detail, and its thumb joins the wrist too high.
- The tool swing ends at about shin height above flat ground, as if it struck rubble, and the hands do not slide along the handle as a real worker's would. Between two frames of the fast downswing the left hand drifts up to 6 mm off its place. Wrists bend up to 50 degrees on the way.
- Officers and paramedics who wear a radio on the chest hold a second one in the hand.
- Gloves are a slightly thicker hand of one colour, without seams.

![Hands](../CityAssets/Renders/people_hands.jpg)

**Clothing**
- Cloth is a smooth shell with shallow folds. There is no simulated drape, no seams beyond the main ones and no wear or dirt.
- At the shoulders, armpits and knees cloth stretches to between two and three times its length in the most extreme poses. It shows as smearing of the weave.
- Layers cut through each other in places: the lanyard through a shirt collar, a vest strap through a uniform collar, a shirt at the armpit of a suit, trousers through the back of a T-shirt on the light model.
- High collars gape at the front and some cut into the chin. Loose straps end abruptly. Some tunic buttons are half sunk.
- Jackets and tunics cling to the seat from behind instead of hanging from the shoulder blades.

![Materials](../CityAssets/Renders/people_materials.jpg)

**Distance**
- LOD2 loses pockets, badges, radios and all expressions, has angular shoulders and a painted face. Switching level up close is a visible jump.

![Levels of detail](../CityAssets/Renders/people_lods.jpg)

**Rendering**
- These pictures come from Blender Cycles. Light scattering in skin is not stored in GLB files, so skin looks harder in the observer and would need its own material in Unreal.

## In the observer

A uniform is one model, but its wearers are not one person. `people.js` gives each of them, for as long as they live, one of the heads that fit under the same hat, the skin and hands that go with it, a height within 3.5%, and, for people in private clothes, one of 12 tops and 8 trousers. All clothing and equipment of a figure is one surface with the weave, roughness and metal in its vertices, so a person is drawn in about 10 calls instead of 37. `gait.js` keeps the ball of a planted foot in place and leans the body into turns and starts; `seats.js` lets people down into a vehicle.

Measured or scanned heads, groomed hair and simulated cloth would help most. Each needs source data or tools that this project does not have, so they are listed as tasks rather than promised.
