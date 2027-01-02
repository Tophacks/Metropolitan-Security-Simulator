// SPDX-License-Identifier: Apache-2.0
#include "Emergency/Demonstration.h"

#include "Institutions/Fleet.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace metro {

const std::vector<Demonstration>& demonstrations() {
    static const std::vector<Demonstration> all = {
        {"response", "Emergency response through traffic", "Crews with lights and sirens; drivers pull over and let them through",
         "violent_crime", "downtown", 0.6, 700, 16.8},
        {"collision", "Collision with several services", "Police, firefighters and ambulance crews at two crashed vehicles",
         "traffic_collision", "downtown", 0.8, 120, 10},
        {"crime_scene", "Secured crime scene", "Tape, guards, markers and investigators", "homicide", "residential", 0.8, 0, 10},
        {"missing_person", "Search for a missing person", "Crews divide the streets, ask people and follow what they learn",
         "missing_person", "residential", 0.6, 0, 10},
        {"fire", "Building fire and evacuation", "Hoses, people coming out, firefighters going in", "fire", "downtown", 0.8, 0,
         10},
        {"medical", "Medical emergency", "A patient is assessed, carried to the ambulance and driven to hospital",
         "medical_emergency", "residential", 0.7, 0, 10},
        {"recovery", "Obstruction and recovery", "Crashed vehicles are winched onto a recovery truck and the street is cleared",
         "traffic_collision", "residential", 0.5, 120, 10},
        {"rescue", "Multi-agency rescue", "A building has collapsed; several services look for people under the rubble",
         "building_collapse", "downtown", 0.8, 0, 10},
        {"air_rescue", "Rescue helicopter", "It takes off, lands near somebody who is badly hurt and brings them to hospital",
         "medical_emergency", "residential", 0.95, 0, 10},
        {"air_search", "Search from the air", "A police helicopter circles over the streets while crews search them on foot",
         "missing_person", "residential", 0.6, 0, 10},
    };
    return all;
}
const Demonstration* demonstration(const std::string& key) {
    for (const auto& d : demonstrations())
        if (key == d.key) return &d;
    return nullptr;
}
void prepareDemonstration(const Demonstration& d, Scenario& s) {
    if (d.vans) s.tuning.deliveryVans = std::max(s.tuning.deliveryVans, d.vans);
}

namespace {
const ControlledScene* sceneFor(const World& w, Id incident) {
    for (const auto& s : w.emergency.scenes)
        if (s.incident == incident) return &s;
    return nullptr;
}
int workingAt(const World& w, Id incident, std::initializer_list<Chore> chores) {
    int n = 0;
    for (const auto& b : w.society.beats)
        n += b.there && b.unit != kNone && at(w.units, b.unit).incident == incident &&
             std::find(chores.begin(), chores.end(), b.chore) != chores.end();
    return n;
}
/// Whether there is something to see now, and then what to look at.
std::string worthWatching(const Simulation& sim, const std::string& key, Id incident) {
    const World& w = sim.w;
    const std::string scene = "scene:" + std::to_string(incident);
    const ControlledScene* s = sceneFor(w, incident);
    std::set<Id> services;
    for (Id u : at(w.incidents, incident).units)
        if (at(w.units, u).status == UnitStatus::OnScene) services.insert(at(w.units, u).agency);
    if (key == "response") { // on its way, with others on the same street
        for (const auto& u : w.units) {
            if (u.incident != incident || u.status != UnitStatus::Responding || u.vehicle == kNone) continue;
            const Id mover = at(w.vehicles, u.vehicle).mover;
            if (mover == kNone || !at(w.movers, mover).priority) continue;
            const Mover& m = at(w.movers, mover);
            double ahead = 0; // far enough from the scene to be watched for a while
            for (Id k = m.step; k < sizeOf(m.path); ++k) ahead += at(w.edges, at(m.path, k)).length;
            if (m.stage != Stage::Network || ahead < (w.now - at(w.incidents, incident).reported < kHour ? 500 : 150)) continue;
            double x, y, h;
            sim.vehiclePosition(at(w.vehicles, u.vehicle), x, y, h);
            int others = 0;
            for (const auto& v : w.vehicles) {
                if (v.id == u.vehicle || v.mover == kNone) continue;
                double a, b, c;
                sim.vehiclePosition(v, a, b, c);
                others += std::hypot(a - x, b - y) < 80 && std::abs(std::cos(c - h)) > 0.7;
            }
            if (others >= 2) return "vehicle:" + std::to_string(u.vehicle);
        }
    } else if (key == "collision") {
        if (s && services.size() >= 2 && workingAt(w, incident, {Chore::Free, Chore::Direct, Chore::Set}) >= 1) return scene;
    } else if (key == "crime_scene") {
        if (s && s->secured && s->stage == SceneStage::Examination &&
            workingAt(w, incident, {Chore::Examine, Chore::Record}) >= 1)
            return scene;
    } else if (key == "missing_person") {
        for (const auto& q : w.emergency.searches)
            if (q.incident == incident && q.unitMinutes > 6)
                for (const auto& b : w.society.beats)
                    if ((b.chore == Chore::Search || b.chore == Chore::Look) && b.there && b.unit != kNone &&
                        at(w.units, b.unit).incident == incident)
                        return "officer:" + std::to_string(b.person);
    } else if (key == "fire") {
        if (s && s->heat > 0.2 && workingAt(w, incident, {Chore::Hose}) >= 1) return scene;
    } else if (key == "medical") {
        for (const auto& p : w.society.patients)
            if (p.incident == incident && p.stage == CareStage::Treating && p.medic != kNone)
                return "officer:" + std::to_string(p.medic);
    } else if (key == "recovery") {
        for (const auto& v : w.vehicles)
            if (s && v.place.kind == PlaceKind::Vehicle &&
                std::find(s->vehicles.begin(), s->vehicles.end(), v.id) != s->vehicles.end())
                return "vehicle:" + std::to_string(v.place.id);
    } else if (key == "rescue") {
        if (s && services.size() >= 2 && workingAt(w, incident, {Chore::Free, Chore::Hose, Chore::Carry, Chore::Inside}) >= 1)
            return scene;
    } else if (key == "air_rescue" || key == "air_search") {
        for (const auto& a : w.aviation.fleet) {
            const Id unit = at(w.vehicles, a.vehicle).unit;
            if (a.body.ground || unit == kNone) continue;
            if (key == "air_rescue" ? at(w.units, unit).incident == incident && a.phase == FlightPhase::Climbing
                                    : a.incident == incident && a.phase == FlightPhase::Orbiting)
                return "vehicle:" + std::to_string(a.vehicle);
        }
    }
    return {};
}
} // namespace

Staged stageDemonstration(Simulation& sim, const Demonstration& d, const std::function<void()>& each) {
    World& w = sim.w;
    Staged out;
    const bool air = std::string(d.key).starts_with("air_");
    if (air && w.now == 0)
        for (const char* key : {"metropolitan_police", "fire_ems"})
            for (Id a = 0; a < sizeOf(w.agencies); ++a)
                if (at(w.agencies, a).key == key) {
                    Command order;
                    order.type = CommandType::EstablishAirService, order.a = a, order.b = 1;
                    sim.apply(order); // refused when it has one already
                }
    const SimTime begin = kDay + static_cast<SimTime>(d.hour * static_cast<double>(kHour));
    if (w.now < begin) sim.advanceTo(begin);
    Command c;
    c.type = CommandType::TriggerIncident, c.x = d.severity;
    for (Id i = 0; i < sizeOf(w.scenario.incidentTypes); ++i)
        if (at(w.scenario.incidentTypes, i).key == d.type) c.a = i;
    c.b = 0;
    for (Id i = 0; i < sizeOf(w.districts); ++i)
        if (std::string(kDistrictKindNames[idx(at(w.districts, i).kind)]) == d.where) {
            c.b = i;
            break;
        }
    const auto wrecks = [&] {
        return std::any_of(w.emergency.crashes.begin(), w.emergency.crashes.end(),
                           [&](const auto& k) { return k.incident == out.incident && !k.parties.empty(); });
    };
    for (int tries = 0; tries < 12; ++tries) { // a recovery needs vehicles, and at times nobody drives there
        if (tries) sim.advance(kMinute);
        out.incident = sizeOf(w.incidents);
        if (!sim.apply(c).empty()) {
            out.incident = kNone;
            return out;
        }
        if (std::string(d.key) != "recovery" || wrecks()) break;
    }
    for (const SimTime end = w.now + 4 * kHour; w.now < end && !out.reached;) {
        sim.advance(5);
        if (each) each();
        // Everybody was round the corner, or nobody needed a helicopter: another call, for which somebody may have to come from
        // further away.
        if ((air || std::string(d.key) == "response") && w.now - at(w.incidents, out.incident).created > 25 * kMinute) {
            const Id another = sizeOf(w.incidents);
            if (sim.apply(c).empty()) out.incident = another;
        }
        out.follow = worthWatching(sim, d.key, out.incident);
        out.reached = !out.follow.empty();
    }
    if (!out.reached) out.follow = "scene:" + std::to_string(out.incident);
    const Incident& inc = at(w.incidents, out.incident);
    out.x = at(w.nodes, inc.node).x, out.y = at(w.nodes, inc.node).y;
    if (const ControlledScene* s = sceneFor(w, out.incident)) out.x = s->x, out.y = s->y;
    return out;
}

} // namespace metro
