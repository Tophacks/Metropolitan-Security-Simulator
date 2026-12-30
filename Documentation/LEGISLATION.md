# Legislation

Four fictional Acts govern the services of Town12. They are data, in the `legislation` section of
`Simulation/Data/town12.json`: each Act has a key, a title and a `version`; each section has an identifier, a text for people and a
`rule` with `matters`, `tiers`, `agencies` and `value` for the engine. A scenario with a rule that the engine does not know is
refused, so a section cannot be mere text. The Acts are stored in every save, and an older save keeps the law it was made under
(none, for cities from before this version). The code is `Simulation/World/Law.h` and `Simulation/Institutions/Law.cpp`.

| Act | Rules | Where the engine asks |
| --- | --- | --- |
| Metropolitan Policing Act | `leads`, `arrest_powers`, `detention_hours`, `dispersal_share`, `request_hours`, `request_strain`, `immediate_danger`, `joint_severity` | who is in charge of an incident and who investigates it; who may detain; how long somebody is held; when an assembly may be told to leave; which crews of other services may be sent |
| Federal Security Act | `leads`, `federal_offence`, `concurrent`, `share_intelligence` | whose case it is; which assessments an investigator can use |
| Emergency Management Act | `emergency_calls`, `emergency_hours`, `emergency_days`, `emergency_review_days` | application, declaration, expiry and review |
| Police Accountability Act | `independent_harm`, `inquiry_days`, `leadership_findings` | who inquires, by when, and when a chief has to answer |

## The law and what people do

The law says what is permitted; people decide. These departures happen for reasons in the simulation, never by quota:

* an agency keeps a federal case to itself (little cooperation, a chief of little integrity);
* investigators hold somebody past the limit (poor culture, little integrity);
* a commander tells a whole assembly to leave because of a few people (a wrong estimate of numbers, or indifference).

Each is recorded as a `Breach` when it happens. No view mentions it. It is found when the person concerned objects, when the rival
service hears of it, or by the oversight commission, whose means the minister sets. Then it costs reputation and the government's
confidence and counts towards the findings for which the leadership answers. Many are never found.

## Jurisdiction

An agency's own mandate says what it would like to do; `leads` says what it may lead. An ordinary crime in the Parliament Quarter
belongs to the city's police, however serious it is. (Before this version the Federal Police led there. That was wrong.) Municipal
and provincial police share some matters, and may quarrel about them as before.

* **Assistance.** Crews of another service come to an incident only when the lead service lacks the ability altogether, there is
  immediate danger, the matter is concurrent, there is a protocol, joint operation or emergency, or the other service has agreed.
  A duty officer without a free crew asks up to two neighbours. They weigh cooperation, policy, urgency and their own free crews,
  and can decline. A service whose workload stays high asks for standing assistance, which ends after twelve hours.
* **Joint investigations.** Whoever holds a serious case that does not move may ask another service to join.
* **Transfers.** Investigators find out what kind of matter they have. A federal offence goes to a federal service, or is worked on
  together when that service is full. A case that only looked federal comes back.
* **Own enquiries.** A service that is fairly sure about a group may come across offences nobody reported and open a case. Federal
  services do so for federal offences only.

The minister does not take part in any of this, and there is no order for it.

## Emergencies

When six calls have had nobody for a quarter of an hour, two hours in a row, the most burdened service applies for a declaration.
The request is on the minister's desk; after two hours the vice-minister decides on the numbers. While it lasts, services help each
other without requests. It ends when they cope again, and after three days in any case. Ten days later the oversight commission says
whether it was justified, and the government's confidence follows.

## Tests

`society.law`: refusal of unknown rules, jurisdiction in every district, transfers of smuggling cases, a legal basis for every lent
crew, limits of detention, secrecy of undiscovered breaches. `society.emergency`: three overrun cities in which the minister agrees,
declines or says nothing, including a save during the emergency.
