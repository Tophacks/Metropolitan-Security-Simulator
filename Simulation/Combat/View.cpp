// SPDX-License-Identifier: Apache-2.0
// What the picture is told about engagements. It adds nothing: every state, use of equipment and effect is one of the simulation.
#include "Combat/View.h"
#include "Combat/Ground.h"
#include "Establishment/View.h"
#include "World/Identity.h"
#include "World/JsonView.h"
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>

namespace metro::combat {
namespace {

void person(const Simulation& sim, std::string& out, const Engagement& e, const Actor& a) {
    const Identity who = identityOf(static_cast<uint32_t>(a.look));
    double base = 0, bx, by, bh;
    if (a.at.level == 0 && a.stair < 0) {
        const Point2 near{a.at.x, a.at.y};
        Place p{PlaceKind::Point, kNone, near.x, near.y, 0};
        if (!sim.w.nodes.empty() && e.closed != kNone) p.id = at(sim.w.edges, e.closed).from;
        sim.placePosition(p, bx, by, bh, &base);
    }
    Obj o(out);
    o.integer("id", a.id);
    if (a.key >= 0) {
        o.integer("key", a.key);
        const Id id = static_cast<Id>(a.key / 4);
        if (a.key % 4 == 2) {
            const Person& p = at(sim.w.people, id);
            o.str("name", p.name);
            o.integer("agency", p.agency);
            o.str("uniform", est::uniformOf(sim, id));
        }
    }
    o.str("side", nameOf(kSideNames, a.side));
    o.integer("group", a.group);
    o.integer("build", who.build), o.integer("clothes", who.clothes);
    if (!a.dress.empty()) o.str("uniform", a.dress);
    o.str("state", nameOf(kStateNames, a.state));
    o.str("intent", nameOf(kIntentNames, a.intent));
    o.str("force", nameOf(kForceNames, a.force));
    o.str("tool", nameOf(kToolNames, a.drawn));
    if (a.switchUntil > 0) o.str("changing", nameOf(kToolNames, a.wanted));
    if (a.firearm) o.flag("firearm", true), o.integer("loaded", a.loaded), o.integer("spare", a.spare);
    if (a.device) o.integer("charges", a.charges);
    o.num("raised", a.raised, 2);
    o.num("x", a.at.x), o.num("y", a.at.y), o.num("h", a.heading), o.integer("level", a.at.level);
    if (base != 0) o.num("base", base, 2);
    o.num("speed", std::hypot(a.vx, a.vy), 2);
    if (a.crouched) o.flag("crouched", true);
    if (a.covered) o.flag("covered", true);
    if (a.down) o.flag("down", true);
    if (a.yielded) o.flag("yielded", true);
    if (a.restrained) o.flag("restrained", true), o.integer("holder", a.holder);
    if (a.aided) o.flag("aided", true);
    if (a.gone) o.flag("gone", true);
    if (a.stair >= 0) o.flag("stairs", true);
    o.num("health", a.health, 2), o.num("stamina", a.stamina, 2), o.num("stress", a.stress, 2), o.num("resolve", a.resolve, 2);
    if (a.bleeding > 0) o.flag("bleeding", true);
    o.integer("target", a.target);
    o.str("task", nameOf(kTaskNames, a.task));
    int aware = 0;
    for (const Belief& b : a.beliefs) aware += b.sees;
    o.integer("sees", aware);
    if (a.going) o.num("gx", a.goal.x, 2), o.num("gy", a.goal.y, 2);
    if (a.gone) return;
    list(o.key("trail"), a.trail, [&](const double& v) { appendNumber(out, v); });
}

void write(const Simulation& sim, std::string& out, const Engagement& e, bool full, bool ground) {
    Obj j(out);
    j.integer("id", e.id);
    j.flag("staged", e.staged);
    if (e.incident != kNone) j.integer("incident", e.incident);
    if (e.contact != kNone) j.integer("contact", e.contact);
    j.num("x", e.x, 2), j.num("y", e.y, 2), j.num("half", e.half, 1);
    j.integer("tick", e.tick), j.integer("started", e.started);
    j.flag("over", e.over);
    j.str("ending", nameOf(kEndingNames, e.ending));
    j.integer("shots", e.shots), j.integer("reinforced", e.reinforced);
    if (!e.over) list(j.key("actors"), e.actors, [&](const Actor& a) { person(sim, out, e, a); });
    list(j.key("groups"), e.groups, [&](const Group& b) {
        Obj o(out);
        o.str("side", nameOf(kSideNames, b.side));
        o.integer("leader", b.leader);
        o.str("task", nameOf(kTaskNames, b.task));
        o.str("formation", nameOf(kFormationNames, b.formation));
        o.num("gx", b.goal.x, 2), o.num("gy", b.goal.y, 2), o.integer("gl", b.goal.level);
        o.integer("orders", b.order);
    });
    list(j.key("cues"), e.cues, [&](const Cue& c) {
        if (!full && c.t < e.tick - 60) return;
        Obj o(out);
        o.integer("t", c.t);
        o.str("kind", nameOf(kCueNames, c.kind));
        o.integer("who", c.who);
        if (c.target >= 0) o.integer("target", c.target);
        o.num("x", c.x, 2), o.num("y", c.y, 2), o.num("z", c.z, 2);
        if (c.target >= 0) o.num("tx", c.tx, 2), o.num("ty", c.ty, 2), o.num("tz", c.tz, 2);
        if (c.effect) o.flag("effect", true);
        if (c.kind == CueKind::Order) o.str("note", nameOf(kTaskNames, static_cast<Task>(c.note)));
        if (c.kind == CueKind::Formation) o.str("note", nameOf(kFormationNames, static_cast<Formation>(c.note)));
        if (c.kind == CueKind::Over) o.str("note", nameOf(kEndingNames, static_cast<Ending>(c.note)));
        if (c.kind == CueKind::Draw) o.str("note", nameOf(kToolNames, static_cast<Tool>(c.note)));
    });
    if (full) // for those who review it: what was claimed and what came of it, not what was true
        list(j.key("records"), e.records, [&](const ForceRecord& r) {
            Obj o(out);
            o.integer("t", r.t), o.integer("who", r.who), o.integer("target", r.target);
            o.str("force", nameOf(kForceNames, r.level));
            o.num("believed", r.believed, 2), o.num("armed", r.armed, 2), o.num("distance", r.distance, 1),
                o.num("stress", r.stress, 2);
            o.integer("uses", r.uses), o.integer("hits", r.hits), o.num("harm", r.harm, 2);
            o.str("outcome", r.outcome);
        });
    if (!ground || e.over) return;
    const Ground& g = sim.engagementGround(e);
    list(j.key("levels"), g.levels, [&](const Level& l) {
        Obj o(out);
        o.integer("building", l.building), o.integer("floor", l.floor), o.num("z", l.z, 2);
    });
    list(j.key("houses"), e.houses, [&](Id h) { out += std::to_string(h); });
    list(j.key("solids"), g.solids, [&](const Solid& s) {
        Obj o(out);
        o.str("kind", nameOf(kSolidNames, s.kind));
        o.integer("level", s.level);
        o.num("x", s.x, 2), o.num("y", s.y, 2), o.num("h", s.heading), o.num("hx", s.hx, 2), o.num("hy", s.hy, 2),
            o.num("t", s.height, 2);
        if (*s.item) o.str("item", s.item);
    });
    list(j.key("stairs"), g.stairs, [&](const Stair& s) {
        Obj o(out);
        o.integer("from", s.from), o.integer("to", s.to);
        o.num("x0", s.x0, 2), o.num("y0", s.y0, 2), o.num("x1", s.x1, 2), o.num("y1", s.y1, 2);
    });
}
} // namespace
} // namespace metro::combat

namespace metro {

std::string engagementsJson(const Simulation& sim, double x, double y, double radius, bool ground) {
    using namespace combat;
    std::string out;
    {
        Obj j(out);
        j.integer("now", sim.w.now);
        j.flag("enabled", sim.w.engagements.enabled);
        list(j.key("engagements"), sim.w.engagements.list, [&](const Engagement& e) {
            if (!e.over && std::hypot(e.x - x, e.y - y) < radius) write(sim, out, e, false, ground);
        });
        // The latest that are over, for whoever wants to read what happened.
        list(j.key("past"), sim.w.engagements.list, [&](const Engagement& e) {
            if (!e.over || e.id + 12 < static_cast<Id>(sim.w.engagements.list.size())) return;
            Obj o(out);
            o.integer("id", e.id), o.integer("started", e.started), o.num("x", e.x, 1), o.num("y", e.y, 1);
            o.str("ending", nameOf(kEndingNames, e.ending));
            o.num("seconds", static_cast<double>(e.tick) / kTicks, 0);
            o.integer("shots", e.shots);
            o.integer("people", static_cast<int64_t>(e.actors.size()));
        });
    }
    return out;
}

std::string engagementJson(const Simulation& sim, int id, bool ground) {
    using namespace combat;
    if (id < 0 || id >= sizeOf(sim.w.engagements.list)) return "null";
    std::string out;
    write(sim, out, at(sim.w.engagements.list, id), true, ground);
    return out;
}

} // namespace metro
