# Helicopters

A helicopter is a vehicle of an agency like its cars. It is bought, crewed, sent, refuelled, serviced, damaged and repaired by the same code. Two things are its own: how it gets from one place to another, and that it needs a place to land.

Code: [`Physics/FlightDynamics`](../Physics/FlightDynamics.h) (the machine in the air), [`Simulation/Aviation`](../Simulation/Aviation/State.h) (who flies where and why), `Tools/command_centre/static/aircraft.js` (what you see and hear). Tests: `aviation.*`.

![Two medics carry a patient on a stretcher to the rescue helicopter, which waits with turning blades on a square](images/rescue_helicopter.jpg)

## The flight

A rigid body below one rotor, ten steps in a simulated second. The pilot asks for a speed, a rate of climb and a heading; the machine leans to get them, and the lean is what accelerates it. So pitch, roll and yaw follow from the flight and are not drawn on top.

| | Police helicopter | Rescue helicopter |
|---|---|---|
| Mass | 2,700 kg | 3,900 kg |
| Cruise | 58 m/s | 62 m/s |
| Climb, greatest sink rate | 8 and 5 m/s | 7.5 and 4.5 m/s |
| Fuel, use when hovering | 520 kg, 0.05 kg/s | 720 kg, 0.07 kg/s |
| Rotor to full speed | 28 s | 32 s |
| Crew, passengers | 2 and 1 | 2 and 3 |
| Price, without the base (0.9 M) | 3.4 M | 5.2 M |

The numbers are chosen to be plausible for the size. They belong to no real type.

**Phases**: parked, starting, climbing, cruising, hovering or orbiting, approaching, landing, stopping. On its way it stays 30 m above everything near the line of flight, and it does not descend below that until it is over its landing place. Close to the ground the rotor carries more.

**Weather**: the wind depends on the weather, turns from day to day and comes in gusts. It pushes the machine, which has to lean against it. Nobody takes off in a storm or in snow.

**Landing places** come from the map: open ground without houses, trees or traffic, and one pad beside a station of the agency. One machine at a time.

## What they are for

- **Rescue helicopter** (fire and ambulance service): goes to people in danger far from the road, and takes the badly hurt to hospital when the road would be slower. The crew lands within 230 m, walks there, and carries the patient back on a stretcher (`litter.js`, also used at ambulances).
- **Police helicopter**: one patrol per shift in daylight, searches for missing people, and circles above armed incidents. It sees and reports. It carries no weapons.
- Afterwards they go home by themselves: when the task is over, when fuel gets low (a reserve for the way home is always kept), when the shift ends, or when the weather closes in.

## Agencies and money

An agency has a helicopter, an air support division with its pilots, and a pad; or none of it. In a new city the Metropolitan Police and Fire & EMS have one each. The minister can order one for an agency that can use it: in the command centre, in the record of the agency, **Order a helicopter**. It is paid from that agency's budget and arrives after three months. Fuel is paid per flight, and there is a service after 25 hours in the air.

Older saves and the headless `run` begin without air services, so their cities are the same as before.

## Measured

Simulation only, Town12. A week with both machines (test `aviation.week`): every flight that began also ended on a landing place; no machine was below a roof, inside a house or without fuel at any second. The city was saved and loaded in flight and rebuilt from its command log, with the same result each time. A flight costs 10 small steps per second and machine, and nothing when nobody flies.

## Not done

- No pilots are visible in the cockpit.
- No winch: where nobody can land, the crews go by road or boat.
- No engine failures or emergency landings. A helicopter that is out of order stays where it is and is brought back by road.
- The Unreal view does not show helicopters in flight.
- The training yard has none.
