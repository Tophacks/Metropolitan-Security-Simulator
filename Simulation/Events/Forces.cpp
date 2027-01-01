// SPDX-License-Identifier: Apache-2.0
#include "Events/Forces.h"
#include "World/Simulation.h"

#include <algorithm>
#include <array>

namespace metro {

namespace {
int64_t officerKey(Id p) { return p == kNone ? kNone : 4 * int64_t{p} + 2; }
int64_t residentKey(Id p) { return p == kNone ? kNone : 4 * int64_t{p} + 1; }

/// What can be seen of what a crew does, in the words of the one who leads it.
std::string crewDoes(const PoliceContact& k, Id unit) {
    static constexpr const char* said[] = {"watching",     "talking",   "behind cover", "holding positions", "asking for help",
                                           "falling back", "defending", "taking hold",  "giving first aid"};
    static constexpr const char* told[] = {
        "", "moving up together", "spreading out", "taking cover", "going to take hold", "falling back"};
    const Impression* first = nullptr;
    for (const auto& v : k.views)
        if (v.unit == unit && !v.hurt && (!first || v.officer == k.coordinator || v.response == Response::Talk)) first = &v;
    if (k.stage != ContactStage::Standoff) return "with the person";
    if (k.order != LeaderOrder::None && first && first->officer != k.officer && first->response != Response::Talk)
        return told[idx(k.order)];
    return first ? said[idx(first->response)] : "arriving";
}

/// The crews at an incident, with those who are still on their way.
void crewsAt(const Simulation& sim, Id incident, const PoliceContact* k, std::vector<Force>& all) {
    const World& w = sim.w;
    std::vector<Id> units;
    if (incident != kNone) units = at(w.incidents, incident).units;
    if (k)
        for (const auto& v : k->views) units.push_back(v.unit);
    std::sort(units.begin(), units.end());
    units.erase(std::unique(units.begin(), units.end()), units.end());
    for (Id id : units) {
        const Unit& u = at(w.units, id);
        if (u.crew.empty() || u.agency == kNone || u.vehicle == kNone) continue;
        Force f;
        f.unit = id, f.agency = u.agency, f.leader = officerKey(u.crew[0]);
        f.there = u.status == UnitStatus::OnScene;
        for (Id p : u.crew) ++(at(w.people, p).status == PersonStatus::Active ? f.strength : f.hurt);
        const int special = sim.specialistOf(u);
        f.kind = special >= 0 ? ForceKind::Specialists : k && k->team == id ? ForceKind::ResponseTeam : ForceKind::Crew;
        if (f.kind == ForceKind::ResponseTeam && k->teamLead != kNone) f.leader = officerKey(k->teamLead);
        const std::string& service = at(w.agencies, u.agency).shortName;
        f.name = special >= 0                        ? service + " " + kSpecialismLabels[special]
                 : f.kind == ForceKind::ResponseTeam ? service + " response team"
                                                     : at(w.vehicles, u.vehicle).callsign;
        const bool part = k && std::any_of(k->views.begin(), k->views.end(), [&](const Impression& v) { return v.unit == id; });
        f.doing = !f.there ? "on the way" : part ? crewDoes(*k, id) : "at the scene";
        all.push_back(std::move(f));
    }
}
} // namespace

std::vector<Force> forcesIn(const Simulation& sim, Id encounter) {
    const World& w = sim.w;
    std::vector<Force> all;
    if (encounter <= battleKey(0)) {
        const Id id = battleKey(0) - encounter;
        if (id >= sizeOf(w.campaign.engagements)) return all;
        const Engagement& e = at(w.campaign.engagements, id);
        static constexpr const char* orders[] = {"holding",   "pressing forward", "going round",   "covering",
                                                 "gathering", "falling back",     "waiting behind"};
        for (int i = 0; i < sizeOf(e.battle.squads); ++i) {
            const combat::Squad& q = at(e.battle.squads, i);
            Force f;
            f.side = q.side, f.unit = q.host, f.name = q.name, f.doing = orders[idx(q.order)];
            f.kind = q.side                 ? ForceKind::Group
                     : q.kind == "patrol"   ? ForceKind::Crew
                     : q.kind == "response" ? ForceKind::ResponseTeam
                                            : ForceKind::Specialists;
            if (q.host != kNone) f.agency = at(w.units, q.host).agency;
            if (q.leader >= 0 && q.leader < sizeOf(e.battle.fighters)) f.leader = at(e.battle.fighters, q.leader).key;
            for (const auto& x : e.battle.fighters)
                if (x.squad == i) ++(x.able() ? f.strength : x.activity == combat::Activity::Down ? f.hurt : f.left);
            if (!f.strength) f.doing = "out of it";
            all.push_back(std::move(f));
        }
        std::vector<Force> coming;
        crewsAt(sim, e.incident, nullptr, coming);
        for (Force& f : coming)
            if (std::none_of(all.begin(), all.end(), [&](const Force& x) { return x.unit == f.unit; }))
                all.push_back(std::move(f));
        return all;
    }
    if (encounter <= clashKey(0)) {
        const Id id = clashKey(0) - encounter;
        if (id >= sizeOf(w.society.clashes)) return all;
        const Clash& c = at(w.society.clashes, id);
        const Feud& feud = at(w.society.feuds, c.feud);
        static constexpr const char* aims[] = {"facing the others", "talking", "standing their ground", "pressing forward",
                                               "leaving"};
        for (int side = 0; side < 2; ++side) {
            const CrimeNetwork& g = at(w.regional.networks, side ? feud.b : feud.a);
            Force f;
            f.kind = ForceKind::Group, f.side = side + 1;
            f.name = side ? "Second group" : "First group"; // nobody who looks on knows who they are
            for (const auto& x : c.fighters) {
                if (x.side != side) continue;
                ++(x.down ? f.hurt : x.gone ? f.left : f.strength);
                if (!x.down && !x.gone && (f.leader == kNone || x.civilian == g.leader)) f.leader = residentKey(x.civilian);
            }
            f.doing = !f.strength                                    ? "gone"
                      : c.regroup[static_cast<size_t>(side)] > w.now ? "gathering again"
                                                                     : aims[at(c.aim, side)];
            all.push_back(std::move(f));
        }
        crewsAt(sim, c.incident, nullptr, all);
        return all;
    }
    if (encounter < 0 || encounter >= sizeOf(w.society.contacts)) return all;
    const PoliceContact& k = at(w.society.contacts, encounter);
    static constexpr const char* does[] = {"calm",      "uneasy",    "standing there", "threatening",
                                           "giving up", "attacking", "getting away"};
    Force f;
    f.kind = ForceKind::Person, f.side = 1, f.strength = 1, f.leader = residentKey(k.civilian), f.name = "The person";
    f.doing = k.hiding && k.stance != Stance::Yielding ? "behind something" : does[idx(k.stance)];
    all.push_back(std::move(f));
    crewsAt(sim, k.incident, &k, all);
    return all;
}

} // namespace metro
