// SPDX-License-Identifier: Apache-2.0
// Buildings on fire: the alarm, the people who leave at once, those who hesitate, and what the smoke does to them meanwhile.
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr SimTime kAlarmStep = 15;
} // namespace

/// Somewhere in the street in sight of the door, away from the front of the building.
Place Simulation::musterPoint(Id building) {
    Rng& r = w.society.rng;
    const Place door = doorstep(building);
    Place spot = door;
    for (int i = 0; i < 6; ++i) {
        const double side = r.uniform() < 0.5 ? -1 : 1, aside = side * r.range(8, 24), away = r.range(1.5, 7);
        spot = doorstep(building, aside);
        spot.x += away * std::cos(spot.heading), spot.y += away * std::sin(spot.heading);
        if (inSight(door.x, door.y, spot.x, spot.y)) break;
    }
    spot.heading = std::atan2(door.y - spot.y, door.x - spot.x); // they watch the building
    return spot;
}

void Simulation::fireAlarm(Id incident) {
    Rng& r = w.society.rng;
    Evacuation e;
    e.incident = incident;
    e.building = at(w.incidents, incident).building;
    e.alarm = w.now + r.between(10, 90);
    const Id id = sizeOf(w.society.evacuations);
    schedule(e.alarm, EventType::AlarmStep, id);
    w.society.evacuations.push_back(std::move(e));
}

void Simulation::alarmStep(Id id) {
    Society& s = w.society;
    Rng& r = s.rng;
    if (at(s.evacuations, id).over) return;
    const Id incident = at(s.evacuations, id).incident, building = at(s.evacuations, id).building;
    const auto waits = [&](Id c) { return soul(c).errand == Errand::Evacuate && soul(c).task == id; };
    if (const auto status = at(w.incidents, incident).status;
        status != IncidentStatus::Reported && status != IncidentStatus::OnScene && w.now > at(w.incidents, incident).reported) {
        at(s.evacuations, id).over = true;
        std::vector<Id> back;
        for (const auto& p : at(s.evacuations, id).people)
            if (waits(p.civilian) && atLarge(at(w.civilians, p.civilian)) && !inContact(p.civilian)) back.push_back(p.civilian);
        for (Id c : back) goHome(c);
        return;
    }
    // Whoever is inside hears the alarm, also those who come back while it is on. Some take it seriously, others finish their
    // call.
    std::vector<Id> leave, hurt;
    {
        Evacuation& e = at(s.evacuations, id);
        const double smoke = at(w.incidents, incident).severity;
        for (const auto& c : w.civilians) {
            if (c.inside != building || !atLarge(c) || inContact(c.id)) continue;
            auto p = std::find_if(e.people.begin(), e.people.end(), [&](const Evacuee& x) { return x.civilian == c.id; });
            if (p == e.people.end()) {
                double hesitation = 30 + r.exponential(150 * (1.2 - 0.6 * soul(c.id).fear));
                if (w.now > e.alarm + 5 * kMinute) hesitation = 0; // whoever comes home now sees the fire
                e.people.push_back({c.id, w.now + static_cast<SimTime>(hesitation), false});
                p = e.people.end() - 1;
            } else if (p->out) {
                p->out = false, p->heeds = w.now;
            }
            const double u = r.uniform();
            if (p->heeds <= w.now)
                p->out = true, leave.push_back(c.id);
            else if (u < 0.004 * smoke * smoke * static_cast<double>(w.now - e.alarm) / kMinute)
                hurt.push_back(c.id);
            else if (smoke > 0.6)
                p->heeds -= kAlarmStep; // nobody doubts it any more
        }
        e.overcome += static_cast<int>(hurt.size());
    }
    for (Id c : hurt) {
        ++s.stats.overcome;
        const Id down = newPatient(c, 0.2 + 0.5 * at(w.incidents, incident).severity * r.uniform(), incident);
        trap(down, incident, TrapKind::Smoke, kNone, building, 60);
    }
    for (Id c : leave) {
        ++s.stats.evacuated;
        const Place spot = musterPoint(building);
        const Place door = doorstep(building);
        stepOut(at(w.civilians, c), door);
        setOut(c, spot, Errand::Evacuate, id);
    }
    schedule(w.now + kAlarmStep, EventType::AlarmStep, id);
}

} // namespace metro
