// SPDX-License-Identifier: Apache-2.0
// What the pages of Operations Mode show: the operations and what they cost, and the state in which people, vehicles and groups
// go into the next one.
#include "World/JsonView.h"
#include "World/Simulation.h"
#include "World/View.h"

#include <algorithm>

namespace metro {

std::string campaignJson(const Simulation& sim) {
    constexpr size_t kShown = 40;
    const World& w = sim.w;
    const Campaign& k = w.campaign;
    std::string out;
    if (!k.on) return "null";
    {
        Obj j(out);
        j.integer("began", k.began), j.integer("next", k.next);
        Mission all; // the sum of those that are over
        int over = 0;
        for (const auto& m : k.missions) {
            if (m.stage != MissionStage::Over) continue;
            ++over;
            all.shots += m.shots, all.hits += m.hits, all.danger += m.danger, all.detained += m.detained;
            all.surrendered += m.surrendered, all.officersHurt += m.officersHurt, all.othersHurt += m.othersHurt;
            all.treated += m.treated, all.deaths += m.deaths;
        }
        const auto counts = [](Obj& o, const Mission& m) {
            o.integer("shots", m.shots), o.integer("hits", m.hits), o.integer("danger", m.danger);
            o.integer("detained", m.detained), o.integer("surrendered", m.surrendered);
            o.integer("officers_hurt", m.officersHurt), o.integer("others_hurt", m.othersHurt);
            o.integer("treated", m.treated), o.integer("deaths", m.deaths);
        };
        {
            Obj t(j.key("total"));
            t.integer("operations", over);
            counts(t, all);
        }
        std::vector<const Mission*> shown;
        for (size_t i = k.missions.size() > kShown ? k.missions.size() - kShown : 0; i < k.missions.size(); ++i)
            shown.push_back(&k.missions[i]);
        list(j.key("operations"), shown, [&](const Mission* m) {
            Obj o(out);
            o.integer("id", m->id), o.str("kind", kMissionKindNames[idx(m->kind)]),
                o.str("stage", kMissionStageNames[idx(m->stage)]);
            o.str("name", m->name), o.str("task", m->task), o.str("outcome", m->outcome);
            o.num("x", m->x), o.num("y", m->y), o.num("level", m->level);
            o.integer("district", m->district), o.integer("building", m->building), o.integer("incident", m->incident);
            o.integer("since", m->since), o.integer("began", m->began), o.integer("ended", m->ended);
            o.integer("crews", m->crews), o.integer("specialists", m->specialists), o.integer("services", m->services);
            counts(o, *m);
        });
        std::vector<const Agency*> services;
        for (const auto& a : w.agencies)
            if (a.can[idx(Capability::Patrol)] || a.can[idx(Capability::Medical)] || a.can[idx(Capability::Tactical)])
                services.push_back(&a);
        list(j.key("services"), services, [&](const Agency* a) {
            int fit = 0, hurt = 0, lost = 0, ready = 0, away = 0, teams = 0;
            for (const auto& p : w.people)
                if (p.agency == a->id)
                    fit += p.status == PersonStatus::Active, hurt += p.status == PersonStatus::Injured,
                        lost += p.status == PersonStatus::Deceased;
            for (Id v : a->vehicles) {
                const VehicleStatus s = at(w.vehicles, v).status;
                ready += s == VehicleStatus::Available || s == VehicleStatus::InUse;
                away += s == VehicleStatus::AwaitingRepair || s == VehicleStatus::InRepair || s == VehicleStatus::WrittenOff;
            }
            for (const auto& u : w.units)
                teams += u.agency == a->id && !u.crew.empty() && u.status != UnitStatus::OffDuty && sim.specialistOf(u) >= 0;
            Obj o(out);
            o.integer("id", a->id), o.str("name", a->shortName);
            o.integer("fit", fit), o.integer("hurt", hurt), o.integer("lost", lost);
            o.integer("vehicles", ready), o.integer("in_repair", away), o.integer("teams", teams);
        });
        list(j.key("groups"), w.regional.networks, [&](const CrimeNetwork& g) {
            int free = 0;
            for (Id c : g.members) {
                const CivilianState s = at(w.civilians, c).state;
                free += s != CivilianState::Custody && s != CivilianState::Hospital && s != CivilianState::Deceased;
            }
            Obj o(out);
            o.integer("members", sizeOf(g.members)), o.integer("at_large", free), o.integer("arms", g.arms);
            o.num("morale", g.morale), o.integer("clashes", g.clashes), o.integer("hurt", g.hurt), o.integer("dead", g.dead);
        });
    }
    return out;
}

} // namespace metro
