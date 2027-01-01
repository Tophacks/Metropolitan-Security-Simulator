// SPDX-License-Identifier: Apache-2.0
// What the command centre shows about tasks, groups and helicopters.
#include "World/View.h"

#include "Institutions/Fleet.h"
#include "World/JsonView.h"
#include "World/Simulation.h"

#include <algorithm>

namespace metro {

std::string taskingJson(const Simulation& sim) {
    constexpr size_t kShown = 30;
    const World& w = sim.w;
    const Tasking& k = w.tasking;
    std::string out;
    {
        Obj j(out);
        {
            Obj s(j.key("stats"));
            for (size_t n = 0; n < k.stats.results.size(); ++n) {
                const auto& r = at(k.stats.results, n);
                Obj o(s.key(kAssignmentKindNames[n]));
                o.integer("given", r[0]), o.integer("completed", r[1]), o.integer("interrupted", r[2]), o.integer("failed", r[3]);
            }
            s.integer("new_routes", k.stats.recoveries), s.integer("directed", k.stats.directed);
            s.integer("substituted", k.stats.substituted);
            s.integer("refills", k.stats.refills), s.num("litres", k.stats.litres, 0);
        }
        list(j.key("groups"), k.groups, [&](const UnitGroup& g) {
            Obj o(out);
            o.str("order", nameOf(kGroupOrderNames, g.order)), o.integer("target", g.target);
            list(o.key("vehicles"), g.vehicles, [&](Id v) {
                Obj q(out);
                bool later = false;
                q.integer("id", v), q.str("callsign", at(w.vehicles, v).callsign);
                q.str("kind", nameOf(kVehicleKindNames, at(w.vehicles, v).kind));
                q.integer("unit", at(w.vehicles, v).unit), q.str("cannot", sim.cannotGo(v, later)), q.flag("later", later);
            });
        });
        std::vector<Assignment> last(k.log.end() - static_cast<std::ptrdiff_t>(std::min(kShown, k.log.size())), k.log.end());
        std::reverse(last.begin(), last.end());
        list(j.key("assignments"), last, [&](const Assignment& a) {
            Obj o(out);
            o.integer("id", a.id), o.integer("unit", a.unit), o.integer("agency", a.agency);
            o.str("callsign", at(w.vehicles, a.vehicle).callsign);
            o.str("kind", nameOf(kAssignmentKindNames, a.kind)), o.str("origin", nameOf(kTaskOriginNames, a.origin));
            o.str("result", nameOf(kTaskResultNames, a.result)), o.str("reason", nameOf(kTaskReasonNames, a.reason));
            o.integer("incident", a.incident), o.integer("began", a.began), o.integer("arrived", a.arrived),
                o.integer("ended", a.ended);
        });
    }
    return out;
}

std::string aviationJson(const Simulation& sim) {
    const World& w = sim.w;
    const AviationState& k = w.aviation;
    std::string out;
    {
        Obj j(out);
        j.flag("flyable", sim.flyable());
        j.integer("flights", k.stats.flights), j.integer("landings", k.stats.landings), j.integer("airlifts", k.stats.airlifts);
        j.integer("patrols", k.stats.patrols), j.integer("overwatches", k.stats.overwatches), j.integer("found", k.stats.spotted);
        j.num("hours", k.stats.hours, 1), j.num("fuel", k.stats.fuel, 0), j.integer("grounded", k.stats.grounded);
        list(j.key("fleet"), k.fleet, [&](const Aircraft& a) {
            const Vehicle& v = at(w.vehicles, a.vehicle);
            Obj o(out);
            o.integer("vehicle", a.vehicle), o.integer("agency", v.agency), o.str("callsign", v.callsign);
            o.str("kind", nameOf(kVehicleKindNames, v.kind)), o.str("phase", nameOf(kFlightPhaseNames, a.phase));
            o.str("task", nameOf(kFlightTaskNames, a.task)), o.num("fuel", a.fuel / rotorSpec(v.kind).capacity, 2);
            o.num("hours", a.hours, 1), o.num("condition", v.condition, 2), o.flag("crewed", v.unit != kNone);
            o.num("x", a.body.x, 0), o.num("y", a.body.y, 0), o.num("height", a.body.z - a.floor, 0),
                o.num("speed", a.body.speed(), 0);
        });
    }
    return out;
}

} // namespace metro
