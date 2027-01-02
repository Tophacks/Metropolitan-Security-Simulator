// SPDX-License-Identifier: Apache-2.0
// What the pages of Operations Mode show: the operations and what they cost, and the state in which people, vehicles and groups
// go into the next one.
#include "World/JsonView.h"
#include "World/Simulation.h"
#include "World/View.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace metro {

namespace {
void writeEngagement(const Simulation& sim, const Engagement& e, std::string& out) {
    const World& w = sim.w;
    Obj j(out);
    j.integer("id", e.id), j.integer("mission", e.mission), j.str("stage", kEngagementStageNames[idx(e.stage)]);
    j.flag("fighting", e.fighting), j.flag("delegated", e.delegated), j.num("cost", e.cost, 0);
    j.str("will", combat::kWillNames[idx(e.battle.sides[0].will)]);
    j.integer("since", e.since), j.integer("first_shot", e.battle.first), j.integer("last_shot", e.battle.last);
    j.flag("reported", w.now > at(w.incidents, e.incident).reported && at(w.incidents, e.incident).lead != kNone);
    struct Sum {
        std::string name;
        int able = 0, down = 0, gaveUp = 0, away = 0, shots = 0;
    };
    std::vector<Sum> sides;
    for (const auto& s : e.battle.sides) sides.push_back({s.name});
    for (const auto& f : e.battle.fighters) {
        Sum& s = at(sides, f.side);
        ++(f.able()                                      ? s.able
           : f.activity == combat::Activity::Down        ? s.down
           : f.activity == combat::Activity::Surrendered ? s.gaveUp
                                                         : s.away);
        s.shots += f.shots;
    }
    list(j.key("sides"), sides, [&](const Sum& s) {
        Obj o(out);
        o.str("name", s.name), o.integer("able", s.able), o.integer("down", s.down), o.integer("gave_up", s.gaveUp);
        o.integer("away", s.away), o.integer("shots", s.shots);
    });
}
} // namespace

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
            o.num("cost", m->cost, 0);
            counts(o, *m);
            o.integer("sheltered", m->sheltered), o.integer("dressed", m->dressed), o.integer("regrouped", m->regrouped);
            int dented = 0, broken = 0, lost = 0; // vehicles of the services, each once, by the worst of it
            std::map<Id, int> worst;
            for (const auto& d : w.damages)
                if (m->incident != kNone && d.incident == m->incident && d.kind == TargetKind::Vehicle &&
                    at(w.vehicles, d.target).agency != kNone) {
                    int& how = worst[d.target];
                    how = std::max(how, d.replacement ? 3 : d.severity >= 0.3 ? 2 : 1);
                }
            for (const auto& [vehicle, how] : worst) dented += how == 1, broken += how == 2, lost += how == 3;
            o.integer("vehicles_dented", dented), o.integer("vehicles_out", broken), o.integer("vehicles_lost", lost);
        });
        j.num("funds", k.funds, 0), j.num("spent", k.spent, 0);
        {
            Obj o(j.key("settings"));
            for (int i = 0; i < static_cast<int>(CampaignSetting::Count); ++i)
                o.num(kSettingNames[i], k.setting(static_cast<CampaignSetting>(i)), 2);
        }
        if (const Engagement* e = sim.engagementNow()) writeEngagement(sim, *e, j.key("engagement"));
        // Every team that could be sent, for whoever commands.
        std::vector<const Unit*> crews;
        for (const auto& u : w.units)
            if (sim.teamKind(u) != TeamKind::Count &&
                (sim.teamFree(u) || (sim.engagementNow() && u.incident != kNone && u.incident == sim.engagementNow()->incident)))
                crews.push_back(&u);
        list(j.key("ready"), crews, [&](const Unit* u) {
            const TeamKind kind = sim.teamKind(*u);
            double fatigue = 0, x, y, h;
            for (Id p : u->crew) fatigue += at(w.people, p).fatigue / static_cast<double>(u->crew.size());
            sim.vehiclePosition(at(w.vehicles, u->vehicle), x, y, h);
            Obj o(out);
            o.integer("unit", u->id), o.str("kind", kTeamKindNames[idx(kind)]), o.integer("agency", u->agency);
            o.str("service", at(w.agencies, u->agency).shortName), o.str("callsign", at(w.vehicles, u->vehicle).callsign);
            o.str("vehicle", nameOf(kVehicleKindNames, at(w.vehicles, u->vehicle).kind));
            o.integer("people", sizeOf(u->crew)), o.num("cost", kTeamCost[idx(kind)], 0);
            o.num("condition", at(w.vehicles, u->vehicle).condition, 2), o.num("kit", u->kit, 2), o.num("fatigue", fatigue, 2);
            o.str("status", nameOf(kUnitStatusNames, u->status));
            o.flag("sent", u->incident != kNone);
            if (const Engagement* e = sim.engagementNow()) {
                o.num("away", std::hypot(x - e->sx, y - e->sy), 0);
                o.flag("reserve", std::count(e->spared.begin(), e->spared.end(), u->id) > 0);
                o.flag("pulled", std::count(e->pulled.begin(), e->pulled.end(), u->id) > 0);
            }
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
            std::string name = factionName(static_cast<Id>(&g - w.regional.networks.data()));
            if (name.rfind("the ", 0) == 0) name.erase(0, 4);
            o.str("name", name);
            o.integer("members", sizeOf(g.members)), o.integer("at_large", free), o.integer("arms", g.arms);
            o.num("morale", g.morale), o.integer("clashes", g.clashes), o.integer("hurt", g.hurt), o.integer("dead", g.dead);
        });
    }
    return out;
}

} // namespace metro
