# Agencies, careers and leadership

How the agencies run themselves, how to configure one, and what a change of leaders does to it. Everything here is fictional and abstract: the simulation knows how long a duty takes and how well it goes, never how it is carried out.

## Organisation

Each agency in a scenario file has an `organisation`. Anything left out gets a default that suits the agency's size.

| Field | Meaning |
|---|---|
| `tier` | `municipal`, `provincial`, `federal`, `marine`, `specialist` or `emergency` |
| `chief_title` | Chief, Commissioner, Director |
| `deputies` | list of `title` and the `branches` each answers for |
| `divisions` | list of `name`, `commander` (title) and `branches`; a branch belongs to one division at most |
| `districts` | list of `district` keys, each with its own commander |
| `staffing` | relative share of the members in each branch |
| `supervisor_share` | sergeants per member |
| `academy_days`, `probation_days`, `retirement_age` | career rules |

The six branches are `patrol`, `investigation`, `administration`, `professional_standards`, `training` and `communications`. Every agency has at least one member in each. A mistake, such as an unknown district or more leaders than people to lead, is refused with a message that names the agency.

In agencies with fewer than 60 members, division and district commanders also work shifts.

## The working day

There are three shifts. A crew attends a briefing, draws equipment, patrols, visits residents, writes its reports, takes a break and hands over. A call interrupts any of these, and leaves a report to write. Members at a desk work on cases, dispatch, teach, review conduct and clear overdue reports. Vehicles go in for service by distance and time. If too few people turn up to crew the vehicles that emergencies need, members are called back at overtime rates.

Neglect adds up. A missed break tires people, a missed handover makes the next briefing worse, and overdue reports slow down cases and lower morale.

## Careers

Recruitment follows vacancies, money, academy places and the agency's reputation. Recruits go through the academy and probation, and may fail either. Members are reviewed every half year; the review leads to praise, coaching or nothing. Vacant ranks are filled on merit, or on favour where the agency's culture is poor. Members transfer between branches, districts and agencies, and they resign or retire.

## What the Director decides

You appoint the chief of each agency and set policy. The chief chooses the deputies and commanders. You never give an order to an officer.

| Decision | Command |
|---|---|
| Appoint or dismiss the chief or commissioner of an agency | `appoint_leader`, `dismiss_leader` |
| Thirteen policies, among them training investment, staff welfare and recruitment standards | `set_policy` |
| Size of an agency and of its departments | `set_strength`, `set_staffing` |
| Which agency leads when two claim the same work | `set_protocol` |
| Funding of the oversight commission | `set_oversight_funding` |
| Overrule or uphold an agency that refuses the commission's advice | `answer_recommendation` |

## How a chief builds a team

A confirmed chief fills a vacancy after three days. An able and honest chief judges candidates on merit; a weak one prefers people who are loyal and liked. Two weeks after taking office a new chief confirms or replaces acting leaders. Once a month a settled chief may replace one deputy or commander who has had half a year in post, if somebody without a post looks clearly better.

While an agency has no confirmed chief, its vacancies are covered by acting leaders, who are less effective. If you dislike a commander, you can replace the chief or change policy, but you cannot remove the commander.

## How leaders matter

Each branch has a command quality from 0 to 1. Its target combines the chief (40%), the deputy (25%), the division commander (20%) and the district commander (15%). A vacant post counts as 0.25, and a new leader needs 60 days to learn the job. The branch follows its target slowly. Command quality then feeds morale, training, dispatch, work at the scene, casework, waste, reputation and public confidence, and those feed each other.

### Measured effect

The same city was run twice. On day 10 the same person became chief of the Metropolitan Police. In one run their abilities were set to 0.9, in the other to 0.2. Nothing else differed, and the chief chose the rest of the team. The table shows the mean over eight seeds in the prototype district with 30 residents, the able chief first.

| Days after the change | 30 | 90 | 365 |
|---|---|---|---|
| Command quality | 0.64 / 0.50 | 0.71 / 0.43 | 0.75 / 0.41 |
| Morale | 0.71 / 0.67 | 0.77 / 0.59 | 0.82 / 0.54 |
| Reputation | 0.67 / 0.64 | 0.70 / 0.58 | 0.74 / 0.48 |
| Public confidence | 0.62 / 0.63 | 0.62 / 0.59 | 0.68 / 0.56 |
| Skill | 0.60 / 0.59 | 0.61 / 0.59 | 0.65 / 0.60 |
| Members who left | 0.0 / 0.4 | 0.1 / 1.1 | 2.6 / 6.6 |
| Minutes from report to closure | 64 / 74 | 64 / 76 | 62 / 78 |
| Overdue reports | 13 / 39 | 24 / 115 | 34 / 288 |
| Change in balance | +$11k / +$26k | +$21k / +$35k | +$282k / −$151k |

In a month, morale and the pace of work change; after a season, reputation follows. Public confidence and money differ by chance until then, and need the full year to show who leads, as do skill and staffing. Headcount itself hardly moves in either run, because recruitment replaces those who leave.

These abilities are extremes. Real candidates lie closer together, so expect smaller differences in play. The tests `simulation.effects_30`, `effects_90` and `effects_365` repeat the experiment on four seeds.

To compare decisions with the candidates a city actually has:

```bash
build/metrosim leadership --agency metropolitan_police --seeds 4
```

## Working together and being watched

Two agencies with an equal claim to an incident may dispute it, which costs time and goodwill. Repeated disputes end in a protocol that settles who leads for a year; you may reverse it. Commanders may also agree on a joint operation, which pools investigators for a limited time.

The oversight commission belongs to no agency. It audits agencies in turn, takes the serious conduct cases and gives advice. An agency has 14 days to answer. If it refuses, you have 30 days to order it or to uphold the refusal. An order costs you some of the chief's trust. You decide the commission's funding, but not its cases or its findings.

## Limits

- Chiefs are not removed for poor results unless you do it, and there are no unions, courts or elections yet.
- When a protocol names a lead, that agency leads every contested incident of the kind. The other one then has much less to do.
- Large emergency services gather overdue reports faster than their few clerks clear them. Raise the share of administration if it matters to you.

## Planned arrests (Town12)

When investigators believe that they know who did it, they do not simply drive there.

1. **Application.** A magistrate reads the case during the day. The law says how strong the evidence has to be. Investigators of
   poor integrity may make a weak case look stronger; that is a breach, and it may never come out.
2. **Plan.** The best free supervisor of the service becomes the commander and answers for the operation. They judge the risk from
   the offence, earlier arrests and shared assessments. Their judgement can be wrong. It decides how many crews go and whether a
   specialised vehicle is asked for. The address comes from the file, and careless investigators sometimes have the wrong one.
3. **Briefing.** Forty minutes before, crews who are free and whose shift is long enough are called together. If there are too few,
   the operation is postponed, at most three times. It is called off when new evidence casts doubt on it, when the person is
   already in custody or in hospital, and when the authorisation has expired.
4. **At the door.** One crew goes to the door and the others stand around the house. The person may open, answer and stay inside, or
   try to get away; that follows from their temper and from how they are spoken to. Commanders wait as long as suits them, go in, or
   leave when it is too dangerous for those who are there.
5. **Afterwards.** What happens with the person is an ordinary police contact, with everything that can go wrong in one. Remaining
   crews search the home, and what they find goes into the case. A visit to the wrong home can lead to a complaint and an inquiry.

The minister sees the service, the district, the commander, the course of events and the result, but no name, and there is no order
that starts, changes or stops an operation. `society.operation` runs four towns for sixteen days and saves one at the door.
