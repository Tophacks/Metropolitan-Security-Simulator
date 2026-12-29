// SPDX-License-Identifier: Apache-2.0
// Which persons and vehicles can be seen around a point, and where exactly. Every row is a simulated individual under its
// permanent number, so whoever comes back to a place finds the same ones there.
#include "Establishment/View.h"
#include "Institutions/Fleet.h"
#include "World/Identity.h"
#include "World/JsonView.h"
#include "World/View.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace metro {

namespace {
/// Nearest first; the number of the entity decides between equals.
void cut(std::vector<EntityView>& list, double x, double y, int most) {
    const auto away = [&](const EntityView& e) { return std::hypot(e.x - x, e.y - y); };
    std::sort(list.begin(), list.end(), [&](const EntityView& a, const EntityView& b) {
        const double u = away(a), v = away(b);
        return u != v ? u < v : a.key < b.key;
    });
    if (sizeOf(list) > most) list.resize(static_cast<size_t>(most));
}

/// What people who are busy with each other can be seen doing, by EntityView::key. Everybody else walks or stands.
std::map<int64_t, const char*> doings(const World& w) {
    std::map<int64_t, const char*> out;
    const Society& s = w.society;
    if (!s.enabled) return out;
    const auto resident = [&](Id id, const char* what) { out[4 * int64_t{id} + 1] = what; };
    const auto officer = [&](Id id, const char* what) { out[4 * int64_t{id} + 2] = what; };
    for (const auto& m : s.meetings)
        if (!m.over && m.since)
            resident(m.a, w.now / 7 % 2 ? "talk" : "listen"), resident(m.b, w.now / 7 % 2 ? "listen" : "talk");
    for (const auto& a : s.assemblies) {
        if (a.phase == AssemblyPhase::Over) continue;
        for (const auto& m : a.members)
            if (m.presence == Presence::Here)
                resident(m.civilian, a.phase == AssemblyPhase::March ? "march" : m.civilian == a.organiser ? "talk" : "attend");
    }
    for (const auto& o : s.offences) { // whoever stands near enough sees it, and so does a camera
        if (o.stage != OffenceStage::Acting) continue;
        const bool violent = o.kind == OffenceKind::Assault || o.kind == OffenceKind::Robbery;
        const bool handles =
            o.kind == OffenceKind::Vandalism || o.kind == OffenceKind::VehicleTheft || o.kind == OffenceKind::Burglary;
        resident(o.offender, violent ? "strike" : handles ? "work" : o.kind == OffenceKind::Disorder ? "argue" : "stand");
        if (o.victim != kNone && violent) resident(o.victim, "stagger");
        if (o.victim != kNone && o.kind == OffenceKind::Disorder) resident(o.victim, "argue");
    }
    for (const auto& k : s.contacts) {
        if (k.stage == ContactStage::Over || k.stage == ContactStage::Transport) continue;
        if (k.stage == ContactStage::Aid) {
            for (const auto& v : k.views) officer(v.officer, v.officer == k.officer ? "treat" : "guard");
            continue;
        }
        if (k.stage == ContactStage::Standoff) {
            for (const auto& v : k.views) {
                const Response r = v.response;
                officer(v.officer, v.hurt                     ? "sit"
                                   : v.sheltered              ? "shelter"
                                   : r == Response::Talk      ? "talk"
                                   : r == Response::Defend    ? "defend"
                                   : r == Response::AskHelp   ? "radio"
                                   : r == Response::Aid       ? "treat"
                                   : r == Response::Apprehend ? "approach"
                                   : v.danger > 0.3           ? "ready"
                                                              : "guard");
            }
            resident(k.civilian, k.stance == Stance::Yielding                                    ? "surrender"
                                 : k.stance == Stance::Menacing || k.stance == Stance::Attacking ? "threaten"
                                 : k.shown                                                       ? "hold"
                                                                                                 : "stand");
            continue;
        }
        const bool talk = k.stage == ContactStage::Talk, turn = w.now / 6 % 2;
        const bool fight = k.stage == ContactStage::Struggle, restrain = k.stage == ContactStage::Restrain;
        resident(k.civilian, talk                                          ? (turn ? "talk" : "listen")
                             : fight                                       ? "shove"
                             : restrain || k.stage == ContactStage::Escort ? "held"
                                                                           : "stand");
        if (k.stage != ContactStage::Approach)
            officer(k.officer, talk ? (turn ? "listen" : "talk") : fight ? "shove" : restrain ? "work" : "escort");
    }
    for (const auto& b : s.beats) {
        static constexpr const char* names[] = {"survey", "examine", "record", "radio", "direct", "survey", nullptr, "talk"};
        const char* what = b.chore == Chore::Chat && w.now / 7 % 3 == 0 ? "listen" : names[idx(b.chore)];
        if (b.there && what) out.try_emplace(4 * int64_t{b.person} + 2, what);
    }
    for (const auto& p : s.patients) {
        if (p.stage == CareStage::Over || p.stage == CareStage::Riding) continue;
        resident(p.civilian, p.harm > 0.3 || p.stage == CareStage::Loading ? "lie" : "sit");
        if (p.stage == CareStage::Treating) officer(p.medic, "treat");
        if (p.stage == CareStage::Loading) officer(p.medic, "carry");
    }
    return out;
}
} // namespace

std::vector<EntityView> visibleEntities(const Simulation& sim, double x, double y, const EntityBudget& budget) {
    const World& w = sim.w;
    std::vector<EntityView> vehicles, people;
    const auto near = [&](const EntityView& e) { return std::hypot(e.x - x, e.y - y) <= budget.radius; };
    const auto outside = [](const Mover& m) { return m.stage != Stage::Network || !m.path.empty(); }; // not on a detour elsewhere
    for (const auto& v : w.vehicles) {
        const Place& at_ = v.place;
        const bool driving = v.mover != kNone && w.now >= at(w.movers, v.mover).entered;
        if (driving ? !outside(at(w.movers, v.mover)) : at_.kind == PlaceKind::None) continue;
        if (!driving && at_.kind == PlaceKind::Space) { // in the garage below, or behind the doors of the engine house
            const Space& s = at(sim.parking().spaces, at_.id);
            if (s.level < 0 || s.kind == SpaceKind::EngineBay) continue;
        }
        EntityView e;
        e.key = 4 * int64_t{v.id};
        e.id = v.id;
        e.vehicle = v.id;
        e.agency = v.agency;
        sim.vehiclePosition(v, e.x, e.y, e.heading, &e.z);
        if (!near(e)) continue;
        e.moving = driving || (at_.kind == PlaceKind::Vehicle && at(w.vehicles, at_.id).mover != kNone);
        e.unit = v.unit;
        vehicles.push_back(e);
    }
    const auto person = [&](const Body& b, int kind, Id id) {
        bool moving = false;
        if (b.mover != kNone) {
            const Mover& m = at(w.movers, b.mover);
            if (m.mode != TravelMode::Walk || w.now < m.entered || !outside(m)) return; // in a vehicle or not out of the door yet
            moving = true;
        } else if (b.at.kind != PlaceKind::Point && b.at.kind != PlaceKind::Node) {
            return;
        }
        EntityView e;
        e.person = true;
        e.officer = kind == 2;
        e.key = 4 * int64_t{id} + kind;
        e.id = id;
        e.moving = moving;
        sim.bodyPosition(b, e.x, e.y, e.heading, &e.z);
        if (near(e)) people.push_back(e);
    };
    for (const auto& c : w.civilians) person(c.body, 1, c.id);
    for (const auto& p : w.people) {
        const size_t before = people.size();
        person(p.body, 2, p.id);
        if (people.size() > before) people.back().agency = p.agency, people.back().unit = p.unit;
    }
    cut(vehicles, x, y, budget.maxVehicles);
    cut(people, x, y, budget.maxPeople);
    vehicles.insert(vehicles.end(), people.begin(), people.end());
    return vehicles;
}

std::string entitiesJson(const Simulation& sim, double x, double y, const EntityBudget& budget) {
    const World& w = sim.w;
    const std::vector<EntityView> all = visibleEntities(sim, x, y, budget);
    const std::map<int64_t, const char*> busy = doings(w);
    std::map<Id, const Damage*> hurt;
    for (const auto& d : w.damages)
        if (d.kind == TargetKind::Vehicle && d.stage != RecoveryStage::Reopened) hurt[d.target] = &d;
    std::string out;
    {
        Obj j(out);
        j.integer("now", w.now);
        list(j.key("vehicles"), all, [&](const EntityView& e) {
            if (e.person) return;
            const Vehicle& v = at(w.vehicles, e.id);
            Obj o(out);
            o.integer("id", v.id);
            o.str("kind", nameOf(kVehicleKindNames, v.kind));
            o.num("x", e.x, 2);
            o.num("y", e.y, 2);
            o.num("h", e.heading, 3);
            if (e.z != 0) o.num("z", e.z, 2);
            o.num("condition", v.condition, 2);
            if (e.moving) o.integer("moving", 1);
            if (v.agency != kNone) o.integer("agency", v.agency);
            if (v.place.kind == PlaceKind::Vehicle) o.integer("on", v.place.id);
            if (!isPrivate(v.kind)) o.str("callsign", v.callsign);
            if (v.unit != kNone) {
                o.integer("unit", v.unit);
                o.str("status", nameOf(kUnitStatusNames, at(w.units, v.unit).status));
            }
            if (const auto d = hurt.find(v.id); d != hurt.end())
                list(o.key("dents"), d->second->hits, [&](const Hit& h) {
                    const double left = 1 - hitRepaired(sim, *d->second, static_cast<size_t>(&h - d->second->hits.data()));
                    out += '[' + std::to_string(h.cell) + ',';
                    appendNumber(out, std::round(h.skin * left * 100) / 100);
                    out += ',';
                    appendNumber(out, std::round(h.body * left * 100) / 100);
                    out += ']';
                });
        });
        list(j.key("people"), all, [&](const EntityView& e) {
            if (!e.person) return;
            const Body& b = e.officer ? at(w.people, e.id).body : at(w.civilians, e.id).body;
            const Identity who = identityOf(b.look);
            Obj o(out);
            o.integer("key", e.key);
            o.integer("id", e.id);
            o.num("x", e.x, 2);
            o.num("y", e.y, 2);
            o.num("h", e.heading, 3);
            if (e.z != 0) o.num("z", e.z, 2);
            o.integer("build", who.build);
            o.integer("clothes", who.clothes);
            if (b.health < 1) o.num("health", b.health, 2);
            if (e.moving) o.integer("moving", 1);
            if (const auto what = busy.find(e.key); what != busy.end()) o.str("doing", what->second);
            if (!e.officer) return;
            const Person& p = at(w.people, e.id);
            o.integer("agency", p.agency);
            if (p.equipped) o.str("uniform", est::uniformOf(sim, p.id)); // off duty they wear their own clothes
            if (p.unit != kNone) {
                o.integer("unit", p.unit);
                o.str("vehicle", nameOf(kVehicleKindNames, at(w.vehicles, at(w.units, p.unit).vehicle).kind));
            }
        });
    }
    return out;
}

} // namespace metro
