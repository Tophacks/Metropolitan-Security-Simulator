# Changelog

What a player notices, the newest first. Details and evidence are in [the ledger](Documentation/LEDGER.md).

## People who look after each other

**Added**

- In a fight, somebody who is hit in the open is pulled behind shelter by a colleague and treated there. Light wounds are dressed in a quiet moment.
- A squad that loses its leader gets another one. People close up, and what is left of a squad joins the next. The report says so.
- **Wait near** for groups: vehicles stand ready a few streets from an incident until you send them in.
- Recorded movements that you have a licence for, for example from Mixamo, can be worn by the people of the game. None is included. See [ANIMATION.md](Documentation/ANIMATION.md).

**Changed**

- People in a fight keep to what they are doing. Before, they ran to and fro, stood in each other and got stuck far more often.
- On long ways on foot, some people turned back and forth between two corners for ever. They arrive now.
- People who march together go round houses. Before, somebody far behind could walk through one.
- Agencies repair small damage themselves, and vehicles with dents stay in service. After days of fighting there are still patrol cars.
- Boats and helicopters that get no nearer are noticed, and others are sent.
- Saving keeps the mood of a criminal group that has lost its leader. Before, it was forgotten, and the city went another way after loading.
- Finding a way on foot takes a quarter of the time, with the same ways. The longer ways of this version had made everyday police work half as expensive again.
- Very large fights cost half as much again.
- The same city number gives a different city than before. Saved games go on.

See [FRONTLINE.md](Documentation/FRONTLINE.md) and [ENGINE.md](Documentation/ENGINE.md).

## Helicopters and command

**Added**

- Helicopters fly. They start, climb over the roofs, lean into their turns, hover, look for a place to land and go home by themselves. The rescue helicopter fetches badly hurt people and those far from a road; the police helicopter patrols by day, searches for missing people and circles above armed incidents.
- They need crews, fuel, service, money and weather that allows it. The minister can order one for an agency.
- A stretcher between two people who carry an injured person. Before, the person slid along the ground.
- **Groups** in Operations Mode: choose vehicles, put them into a group, send it to an incident or a district, or call it back. Whoever cannot come says why, and somebody else goes.
- Cars, trucks and boats need fuel and fill up at their station.

**Changed**

- A crew that cannot go on is replaced at once, and one that gets no nearer takes another way.
- People no longer stand in one another when they talk, protest or work at a scene.
- Stretchers and people under arrest are brought round the houses to the vehicle. Before, some jumped there when the time was up.
- Officers relieved in the street go home at once instead of standing there for up to 17 minutes.
- At planned arrests, each arriving crew made everybody act once more: officers moved too fast, and the person was more likely to open the door the more crews came. Both are fixed. More people now stay inside, so more houses are searched.
- On Windows, saving a game kept the results of responses but lost those of patrols, watches, transports and returns. New saves are complete; what an older save lost cannot be brought back.
- Follow no longer loses somebody who was chosen just before the next report.
- After a fight, wounded people who surrendered wait for the ambulance. Before, the police could take them to a station while a crew went on treating them where they had been.
- On foot, light blows add up for 20 seconds. Before, several of them more than a second apart were never recorded.
- Very large fights cost half as much.
- The same city number gives a slightly different city than before.

See [COMMAND.md](Documentation/COMMAND.md) and [AVIATION.md](Documentation/AVIATION.md).

## Vehicles, streets and grass

**Added**

- Cars, trucks, boats and helicopters have real cabs: seats, steering wheels, dashboards, pedals, door linings. You can look through their windows.
- Two new vehicles in the traffic: a pickup and a box truck.
- Vehicles get dirty with the distance they drive, and rust with their condition. Agency vehicles are cleaned in the workshop, private cars now and then by their owners. Rain makes paint shine.
- Dust behind vehicles on earth and grass, spray on wet roads, foam behind boats.
- Grass near the camera, where the map has grass.

**Changed**

- People who meet on the pavement step aside instead of walking through one another.
- From the street, buildings hidden behind others are no longer drawn: about half the triangles in a narrow street, 1 to 37% fewer in wider places, with the same picture.
- On a slow computer a flight of the camera takes as long as on a fast one.

What came from Frontline, what did not, the measurements and the limits are in [FRONTLINE.md](Documentation/FRONTLINE.md).

## Cameras for every scale

**Added**

- Six cameras with one key each: Strategic, Tactical, Street, Follow, Free and Cinematic, in the city, in Operations Mode and in replays. The training yard has four of them.
- The camera moves softly, at its own speed, also while the city is paused. Field of view, softness, speed and stopping at buildings can be set, and there is a view without perspective.
- Click to choose people, vehicles, units and incidents. A panel says who they are and what they do. G brings you back to them.
- Markers, saved views, and three displays: full, minimal and hidden for recordings.
- For debugging: the road network and the last steps of everybody near.
- Shadows can be set apart from the detail, and the picture gets coarser by itself when the computer is too slow.

**Changed**

- Operations Mode begins with the Tactical camera. It goes along with the operation until you move it, and no new operation takes it from you.
- The older named cameras are behind "More". The keys 1 to 6 now choose the six new ones.
- Up to 250 people can be in the picture in medium detail; it was 45. Whoever is far away is drawn more cheaply.

**Fixed**

- The view filled the memory of the graphics card slowly, because people who left the picture did not give back what they had there.

The keys, the measurements and the limits are in [CAMERA.md](Documentation/CAMERA.md).

## Operations Mode: fights, command and sandbox

**Added**

- Three new kinds of operation: a group holds a street or open country, a group has taken a building, and two groups fight while the services come between them. In Action, 87 of 100 operations now have a real firefight; it was 4.
- People in a fight run, crouch, kneel, go from shelter to shelter, load, help each other, lose their nerve, retreat or give up. Squads advance, go round, support, gather and hold a reserve.
- Response, medical, technical, rescue and negotiation teams gather with the crews before it begins.
- **Command**: choose the teams, pay for them, keep some in reserve, call for more or call them back, and say what they are to achieve. The people in them decide the rest. The commanders take over whenever you like.
- **Sandbox**: choose the operation, place, group, its numbers and weapons, difficulty, intensity, hour and weather. The same city number and settings give the same operations.
- Operations in fields and farmland, with boulders, trunks and low walls as shelter.
- Funds, costs, worn vehicles and used supplies are carried into the next operation.

**Changed**

- When the next operation is far away, for example at a chosen hour, the city passes within seconds.
- The automatic camera keeps clear of houses and trees and stays beside the people in large fights. It also goes to a fight that begins far from the last one, looks past vehicles, and steps back when nobody shoots.
- No operation begins just before or after a change of shift, when few teams are there.
- Within a campaign, response teams keep themselves free for operations.
- Campaigns that were saved before go on with the new operations. The Living City stays as it was.

**Known limits** and measurements are in [OPERATIONS.md](Documentation/OPERATIONS.md). How the fights work and what another game could use of them is in [COMBAT_ENGINE.md](Documentation/COMBAT_ENGINE.md).

## Operations Mode

**Added**

- A main menu with Operations Mode, Living City and the Training yard. The game opens with it.
- Operations Mode: one generated operation after the other, in a city that remembers them. Somebody with a weapon in a street, two groups who meet, or a planned arrest at a home by a municipal, provincial or federal service.
- The camera, the clock and a card follow each operation. Afterwards the card says what came of it and which people, vehicles and groups carry something into the next one. Recordings can be seen again.
- Campaigns are saved apart from living cities, and by themselves after each operation.
- `metrosim operations` and `Benchmarks/operations.py` measure what there is to see.

**Fixed**

- Officers no longer wait behind a corner from which they cannot see the person, and a leader in cover no longer orders the others out of it.

**Known limits** and measurements are in [OPERATIONS.md](Documentation/OPERATIONS.md).

## The living city in conflict

**Added**

- Combat observer: a button in the 3D observer that slows the clock when a dangerous encounter begins anywhere in the city, takes the camera there and gives the speed back afterwards. Notices tell of encounters in any case, with a button for the recording when they are over.
- A list of who takes part in the encounter, how many of them can go on and what they are doing.
- Rival groups act as groups. Their leaders talk, hold, press forward or leave, so meetings end in more ways, and some become real fights. Only with Action and High intensity.
- `metrosim encounters` and `Benchmarks/encounters.py` count what there is to see in a city that nobody touches.

**Changed**

- Specialist teams are on duty at nearly every hour, and set out with the crews of a dangerous planned arrest or after a call about a weapon. Far more of them arrive in time.
- With Action and High intensity some offenders are still there when the police come. The number of reported crimes stays about the same.

**Fixed**

- A specialist vehicle that arrived first at a planned arrest could be taken for the crew that goes to the door.

**Known limits** and measurements are in [COMBAT.md](Documentation/COMBAT.md).

**Saves** made before this load as before. Teams in them keep their shifts until new members join. New cities with the same seed take another course than before.

## Combat and tactical operations

**Added**

- Three profiles for how often things come to a fight: Realism (as before), Action and High intensity. Choose one for a new city or change it while the city runs. An assembly does not become violent because of the profile.
- Specialist teams that officers ask for and the services send or refuse: crisis negotiators, tactical medics, armoured rescue, and technical support with an observation drone or an inspection robot. Municipal, provincial and federal services can found them if they have the people, the money and the equipment. The dashboard lists every request and how it ended.
- 17 fictional pieces of equipment: sidearms, rifles, a carbine, a shotgun, less-lethal launchers, a folding shield, a helmet with an optic, a plate carrier, a headset, a trauma kit, two drones and a robot. They are bought, issued, worn out and repaired like everything else.
- Two vehicles, the support van and the armoured rescue vehicle, and two uniforms, for tactical medics and technical officers.
- Poses for operating a drone, giving up on one's knees and walking hurt. A miss leaves sparks on metal, dust on walls and soil on the ground.

**Changed**

- Poses pass into each other instead of jumping, and a weapon travels between holster and hand.
- The encounter and incident cameras look for a free side past walls, trees and vehicles. When officers keep their distance, the picture is taken from beside them.
- Ambulance crews wait beside their vehicle while somebody armed is close by. Tactical medics go in while others keep watch.
- The observer draws less: see [Benchmarks](Benchmarks/README.md).

**Fixed**

- "New city" failed in Town12 with "the map of this city is not loaded" and stopped the running city.
- A drawn weapon hung in the holster of an officer who came into view while time stood still.

**Known limits**

- Officers take cover behind vehicles only, not behind walls or furniture.
- The inspection robot works inside buildings but is not drawn there.
- Specialist teams are rare with the Realism profile, and a service without the people, money or vehicles for one refuses the request.
- The frame rate on a real graphics card has not been measured, and the Unreal project has not been run with these models.

**Saves** made before this load as before, with the Realism profile. New saves need this version.
