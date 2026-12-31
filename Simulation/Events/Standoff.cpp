// SPDX-License-Identifier: Apache-2.0
// When officers believe that somebody may be dangerous. Every officer present sees with their own eyes, forms an impression that
// can be wrong, weighs what to do and thinks again every few seconds; the person has a will of their own. What officers do here
// is a set of abstract behaviours. Force needs an immediate danger that the officer perceives; carrying something is not enough.
#include "Establishment/Establishment.h"
#include "Institutions/Fleet.h"
#include "Intelligence/Threat.h"
#include "World/Identity.h"
#include "World/Simulation.h"
#include "World/Street.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr double kSquare = 60;      ///< side of a square in the index of buildings
constexpr SimTime kRadioDelay = 12; ///< until a request has been passed on and somebody is sent
constexpr size_t kDecisionsKept = 600, kMomentsKept = 4000;
constexpr double kSafeDistance = 36;
constexpr double kRoundHouses = 250; ///< up to this distance people find the way between the houses, beyond it by the streets
constexpr double kBehindCover = 60;  ///< from there on somebody in cover need not come closer
constexpr double kNear = 45;         ///< whoever is further away than this comes closer before anything else

int64_t squareAt(double x, double y) {
    const auto side = [](double v) { return static_cast<int64_t>(std::floor(v / kSquare)) + 100000; };
    return side(x) * 1000000 + side(y);
}
/// Whether the segment passes through the building.
bool crosses(const Building& b, double ax, double ay, double bx, double by) {
    const double c = std::cos(b.heading), s = std::sin(b.heading);
    const double px = (ax - b.x) * c + (ay - b.y) * s, py = -(ax - b.x) * s + (ay - b.y) * c;
    const double qx = (bx - b.x) * c + (by - b.y) * s, qy = -(bx - b.x) * s + (by - b.y) * c;
    double from = 0, to = 1;
    const auto cut = [&](double p, double q, double half) {
        const double d = q - p;
        if (std::abs(d) < 1e-9) return std::abs(p) < half;
        const double u = (-half - p) / d, v = (half - p) / d;
        from = std::max(from, std::min(u, v)), to = std::min(to, std::max(u, v));
        return from < to;
    };
    return cut(px, qx, b.width / 2 - 0.3) && cut(py, qy, b.depth / 2 - 0.3);
}
double daylight(SimTime now) {
    const int hour = static_cast<int>(now % kDay / kHour);
    return hour >= 7 && hour < 20 ? 1 : 0.55;
}
} // namespace

void Simulation::indexWalls() const {
    if (walled_ != w.buildings.size()) {
        walls_.clear(), corners_.clear();
        for (const auto& b : w.buildings) {
            const double reach = 0.5 * std::hypot(b.width, b.depth);
            for (double x = b.x - reach; x < b.x + reach + kSquare; x += kSquare)
                for (double y = b.y - reach; y < b.y + reach + kSquare; y += kSquare) {
                    auto& list = walls_[squareAt(std::min(x, b.x + reach), std::min(y, b.y + reach))];
                    if (list.empty() || list.back() != b.id) list.push_back(b.id);
                }
        }
        walled_ = w.buildings.size();
    }
}
void Simulation::buildingsAround(double x, double y, double reach, std::set<Id>& out) const {
    indexWalls();
    for (double a = x - reach; a < x + reach + kSquare; a += kSquare)
        for (double b = y - reach; b < y + reach + kSquare; b += kSquare)
            if (const auto found = walls_.find(squareAt(std::min(a, x + reach), std::min(b, y + reach))); found != walls_.end())
                out.insert(found->second.begin(), found->second.end());
}
bool Simulation::inSight(double ax, double ay, double bx, double by) const {
    indexWalls();
    const double length = std::hypot(bx - ax, by - ay);
    const int steps = 1 + static_cast<int>(length / (kSquare / 4));
    int64_t last = -1;
    for (int i = 0; i <= steps; ++i) {
        const double u = static_cast<double>(i) / steps;
        const int64_t square = squareAt(lerp(ax, bx, u), lerp(ay, by, u));
        if (square == last) continue;
        last = square;
        const auto found = walls_.find(square);
        if (found == walls_.end()) continue;
        for (Id b : found->second)
            if (crosses(at(w.buildings, b), ax, ay, bx, by)) return false;
    }
    return true;
}

/// Straight on where the way is clear, and along the streets to the furthest corner in view where it is not.
double Simulation::walkTo(Place& me, const Place& goal, double metres) const {
    const double left = std::hypot(goal.x - me.x, goal.y - me.y);
    if (left < 3 || inSight(me.x, me.y, goal.x, goal.y)) return stride(me, goal.x, goal.y, metres);
    if (left < kRoundHouses && outside(me.x, me.y)) {
        Point2 first;
        const Point2 to = freeGround(goal.x, goal.y);
        if (inSight(me.x, me.y, to.x, to.y)) return stride(me, to.x, to.y, metres), std::hypot(goal.x - me.x, goal.y - me.y);
        if (footpath(me, to.x, to.y, first)) return stride(me, first.x, first.y, metres), left;
    }
    const auto nearest = [&](double x, double y) {
        Id best = goal.id;
        double least = 1e18;
        for (Id n = 0; n < sizeOf(w.nodes); ++n)
            if (const double d = std::hypot(at(w.nodes, n).x - x, at(w.nodes, n).y - y);
                d < least && !at(w.nodes, n).edges.empty())
                least = d, best = n;
        return best;
    };
    // From the goal backwards: the first corner in view is the furthest one on the way.
    const Id from = nearest(me.x, me.y), to = nearest(goal.x, goal.y);
    std::vector<Point2> way;
    for (Id e : at(w.nodes, to).edges)
        if (at(w.edges, e).kind != RoadKind::Water) {
            const RoadFoot f = roadFoot(w, at(w.edges, e), goal.x, goal.y);
            const RoadSpot p = streetSpot(e, f.along, 0);
            if (f.away < 60) way.push_back({p.x, p.y});
        }
    const std::vector<Id> path = from == to ? std::vector<Id>{} : findPath(from, to, false, true);
    way.push_back({at(w.nodes, to).x, at(w.nodes, to).y});
    Id here = to;
    for (auto e = path.rbegin(); e != path.rend(); ++e) {
        const Edge& k = at(w.edges, *e);
        const bool ends = k.to == here; // the road leads towards `here`
        for (const double part : {0.75, 0.5, 0.25}) {
            const RoadSpot p = streetSpot(*e, (ends ? part : 1 - part) * k.length, 0);
            way.push_back({p.x, p.y});
        }
        here = ends ? k.from : k.to;
        way.push_back({at(w.nodes, here).x, at(w.nodes, here).y});
    }
    way.push_back({at(w.nodes, from).x, at(w.nodes, from).y});
    for (const auto& p : way)
        if (std::hypot(p.x - me.x, p.y - me.y) > 1.5 && inSight(me.x, me.y, p.x, p.y)) {
            stride(me, p.x, p.y, metres);
            return left;
        }
    return stride(me, goal.x, goal.y, metres); // in a yard without a way out: better than standing there for ever
}

threat::Observer Simulation::observerOf(Id person) const {
    const Person& p = at(w.people, person);
    threat::Observer o;
    o.fatigue = p.fatigue;
    o.restraint = effectOf(at(w.agencies, p.agency), Policy::ForceRestraint);
    o.awareness = o.judgement = o.tact = p.skill;
    if (minds()) {
        const Officer& m = officer(person);
        const double used = 0.15 * m.practice[idx(Situation::Danger)];
        o.awareness = clamp01(m.skill(Craft::Awareness) + used);
        o.judgement = clamp01(m.skill(Craft::Judgement) + used);
        o.tact = 0.5 * m.skill(Craft::DeEscalation) + 0.5 * m.skill(Craft::Communication);
        o.nerves = clamp01(0.55 * m.trait(Trait::Neuroticism) + 0.55 * m.stress - 0.5 * used);
        o.duty = m.trait(Trait::Conscientiousness);
        o.kindness = m.trait(Trait::Agreeableness);
    }
    if (w.law.enabled && person < sizeOf(w.establishment.members)) { // the trade of a negotiator
        const est::Member& m = at(w.establishment.members, person);
        if (m.division != kNone && at(w.establishment.divisions, m.division).kind == est::DivisionKind::Negotiation)
            o.tact = clamp01(o.tact + 0.4 * m.qualification);
    }
    return o;
}

namespace {
Impression* viewOf(PoliceContact& k, Id officer) {
    for (auto& v : k.views)
        if (v.officer == officer) return &v;
    return nullptr;
}
} // namespace

/// One of the two does something that can be seen. `officer` is the other side when the person acts.
void Simulation::moment(const PoliceContact& k, MomentKind kind, Id officer, bool byPerson, bool effect, std::string tool) {
    Moment m;
    m.t = w.now, m.contact = k.id, m.kind = kind, m.effect = effect, m.tool = std::move(tool);
    m.who = 4 * int64_t{k.civilian} + 1, m.target = officer == kNone ? 0 : 4 * int64_t{officer} + 2;
    double h;
    bodyPosition(at(w.civilians, k.civilian).body, m.x, m.y, h);
    m.tx = m.x, m.ty = m.y;
    if (officer != kNone) bodyPosition(at(w.people, officer).body, m.tx, m.ty, h);
    if (!byPerson) std::swap(m.who, m.target), std::swap(m.x, m.tx), std::swap(m.y, m.ty);
    keepMoment(std::move(m));
}

void Simulation::keepMoment(Moment m) {
    auto& list = w.society.moments;
    list.push_back(std::move(m));
    if (list.size() > kMomentsKept) list.erase(list.begin(), list.begin() + kMomentsKept / 8);
}

/// Threatening somebody with a weapon is an offence of its own, whatever the officers came for.
void Simulation::threatened(PoliceContact& k) {
    k.purpose = Purpose::Arrest;
    if (k.offence != kNone) return;
    Society& s = w.society;
    Offence o;
    o.id = sizeOf(s.offences);
    o.kind = OffenceKind::Disorder;
    o.stage = OffenceStage::Done;
    o.offender = k.civilian;
    o.severity = 0.6;
    o.district = at(w.incidents, k.incident).district;
    o.place = outdoors(at(w.civilians, k.civilian).body);
    o.t = w.now;
    o.incident = k.incident;
    o.contact = k.id;
    s.offences.push_back(o);
    ++s.stats.committed, ++s.stats.reported, ++soul(k.civilian).offences;
    k.offence = o.id;
}

/// What an officer has come to expect of a district and of such situations, rightly or not. It colours the first impression.
double Simulation::expectation(Id person, Id district) const {
    if (!minds()) return 0;
    const Officer& o = officer(person);
    const double local = district < sizeOf(o.watch) ? at(o.watch, district).concern - 0.4 : 0;
    const double culture = at(w.agencies, at(w.people, person).agency).culture;
    return std::clamp(0.15 * local * (1.5 - culture) - 0.1 * std::min(0.0, recall(o, Situation::Danger)), -0.05, 0.2);
}

/// Everybody of the crews that take part, each with an own impression. Whoever arrives later is told what the others think.
void Simulation::gather(PoliceContact& k) {
    const Incident& inc = at(w.incidents, k.incident);
    const auto there = [&](Id unit) { return at(w.units, unit).status == UnitStatus::OnScene; };
    k.helpers.erase(std::remove_if(k.helpers.begin(), k.helpers.end(), [&](Id u) { return !there(u); }), k.helpers.end());
    if (k.stage == ContactStage::Standoff && k.building == kNone)
        for (Id u : inc.units) {
            const Unit& other = at(w.units, u);
            if (u == k.unit || !there(u) || other.crew.empty() || engaged(u) ||
                !at(w.agencies, other.agency).can[idx(Capability::Patrol)] ||
                provides(at(w.vehicles, other.vehicle).kind, Capability::Medical) ||
                (standsBack(other) && specialistOf(other) != static_cast<int>(Specialism::Negotiation)))
                continue;
            k.helpers.push_back(u);
            ++w.society.stats.joined;
        }
    std::vector<Impression> now;
    const auto crew = [&](Id unit) {
        for (Id p : at(w.units, unit).crew) {
            if (const Impression* v = viewOf(k, p)) {
                now.push_back(*v);
            } else {
                const threat::Observer o = observerOf(p);
                Impression fresh;
                fresh.officer = p;
                fresh.unit = unit;
                // What the call said. It may be wrong.
                const bool warned = at(w.scenario.incidentTypes, inc.reportedType).key == "armed_incident" && k.offence != kNone;
                fresh.armed =
                    clamp01((warned ? 0.15 + 0.4 * inc.certainty : 0.04 + 0.06 * inc.reportedSeverity) + 0.08 * (o.nerves - 0.3));
                fresh.doubt = 0.7;
                fresh.next = w.now + 1;
                if (!k.views.empty()) threat::hear(fresh, k.views.front(), 0.8);
                now.push_back(fresh);
            }
            now.back().hurt = at(w.people, p).status != PersonStatus::Active;
        }
    };
    crew(k.unit);
    for (Id u : k.helpers) crew(u);
    k.views = std::move(now);
}

bool Simulation::perceive(PoliceContact& k) {
    if (k.views.empty() || w.now % 5 == 0) gather(k);
    double x, y, h;
    bodyPosition(at(w.civilians, k.civilian).body, x, y, h);
    bool alarm = false;
    for (auto& v : k.views) {
        if (v.hurt) continue;
        const Body& b = at(w.people, v.officer).body;
        double a, c, g;
        bodyPosition(b, a, c, g);
        threat::Sight s;
        s.distance = std::hypot(a - x, c - y);
        s.clear = s.distance < 80 && seesPerson(k, a, c);
        s.light = daylight(w.now);
        if (!s.clear && seesThroughDevice(k, v.officer)) s.clear = true, s.distance = std::min(s.distance, 14.0);
        s.object = k.carries, s.shown = k.shown, s.stance = k.stance;
        threat::look(v, observerOf(v.officer), s, w.society.rng);
        if (v.sees && s.distance < 40) alarm |= (v.armed > 0.5 && (v.seen || k.purpose == Purpose::Arrest)) || v.danger > 0.35;
    }
    if (w.now % 4 == 0) // they tell each other, and believe those they trust
        for (auto& v : k.views)
            for (const auto& other : k.views)
                if (other.officer != v.officer && !other.hurt && !v.hurt && other.sees)
                    threat::hear(v, other, minds() ? clamp01(0.55 + 0.4 * trustIn(officer(v.officer), other.officer)) : 0.6);
    return alarm;
}

/// The person decides too: need, temper and fear against the calm words of an officer and the number of those around.
void Simulation::subjectMoves(PoliceContact& k) {
    Rng& r = w.society.rng;
    Civilian& c = at(w.civilians, k.civilian);
    Character& p = soul(k.civilian);
    double calm = 0;
    int fit = 0;
    bool contained = false, trained = false;
    for (const auto& v : k.views) {
        if (v.hurt) continue;
        ++fit;
        contained |= v.response == Response::Contain;
        if (v.response != Response::Talk || !v.sees) continue;
        calm = std::max(calm, observerOf(v.officer).tact);
        trained |= specialistOf(at(w.units, v.unit)) == static_cast<int>(Specialism::Negotiation);
    }
    const double mood = r.normal(0, 0.015), u = r.uniform();
    // In a livelier city people hold out for longer, except against the words of somebody whose trade it is.
    const double holdout = k.carries == Carries::Weapon ? w.scenario.tuning.frequency().holdout : 1;
    const double worn = (0.004 + 0.004 * std::min(fit, 5)) / holdout + 0.03 * calm / (trained ? 1 : holdout);
    k.nerve = clamp01(k.nerve - worn + 0.009 * p.impulse + 0.007 * p.anger + mood - (w.now - k.since > 30 * kMinute ? 0.02 : 0) +
                      (k.teamStage == TeamStage::Moving ? 0.03 * p.impulse - 0.02 : 0)); // cornered: some give up, some do not
    p.fear = clamp01(p.fear + 0.002 * fit);
    if (k.stance == Stance::Yielding) return;
    if (k.stance == Stance::Menacing || k.stance == Stance::Attacking) threatened(k);
    if (k.stance == Stance::Attacking) { // what was tried a moment ago
        Impression* target = nullptr;
        double nearest = k.distant ? 60 : 25;
        for (auto& v : k.views) {
            const Place& a = at(w.people, v.officer).body.at;
            const double away = std::hypot(a.x - c.body.at.x, a.y - c.body.at.y) + (v.sheltered && k.distant ? 12 : 0);
            if (!v.hurt && away < nearest && (!k.distant || inSight(a.x, a.y, c.body.at.x, c.body.at.y)))
                nearest = away, target = &v;
        }
        if (!k.distant && target && nearest > 1.9 && w.now - k.rush < 10) return; // still running at them
        const int64_t me = 4 * int64_t{k.civilian} + 1;
        if (k.distant && target) { // it has to be in the hand and loaded
            Firearm& f = firearm(me, kNone);
            if (f.loaded + f.spare > 0 && !readyToFire(f, k.id, 4 * int64_t{target->officer} + 2)) return;
            if (f.loaded <= 0) { // nothing left
                k.distant = false, k.stance = Stance::Menacing, k.nerve = clamp01(k.nerve - 0.3);
                return;
            }
        }
        if (!k.distant && nearest > 1.9) target = nullptr; // they did not get there
        k.stance = Stance::Menacing;
        k.rush = 0;
        k.nerve = clamp01(k.nerve - (k.distant ? 0.1 : 0.15));
        const char* armed = k.distant ? "distant" : "near";
        const double luck = r.uniform(), harm = r.range(0.15, 0.75);
        const double reach = k.distant ? 1 - nearest / 90 : 1;
        if (k.distant && target) {
            ++w.society.stats.distant;
            for (auto& v : k.views) // nobody has to see it to know
                if (!v.hurt) v.armed = std::max(v.armed, 0.9), v.danger = std::max(v.danger, 0.7), v.seen = true;
            if (--k.tries <= 0) k.distant = false, k.nerve = clamp01(k.nerve - 0.2); // that was all they meant to do
            takeCover(k);
        }
        const size_t shown = w.society.moments.size();
        if (target) moment(k, MomentKind::Attack, target->officer, true, false, armed);
        const bool struck = target && luck < (target->sheltered ? 0.12 : 0.3) * reach * (1 - 0.5 * k.wound);
        if (target && k.distant) {
            Discharge& d = discharge(firearm(me, kNone), k.id, k.incident, 4 * int64_t{target->officer} + 2, struck, "sidearm");
            d.danger = true;
            if (shown < w.society.moments.size() && !struck)
                w.society.moments[shown].tx = d.tx, w.society.moments[shown].ty = d.ty;
        }
        if (struck) {
            est::Establishment e(*this);
            const double left = harm * (1 - 0.8 * e.protectionOf(target->officer));
            e.injured(target->officer, left, at(w.incidents, k.incident), fit > 1);
            target->hurt = at(w.people, target->officer).status != PersonStatus::Active;
            if (shown < w.society.moments.size()) w.society.moments.back().effect = true;
            if (target->hurt)
                moment(k, MomentKind::Fall, target->officer, false, true), officerDown(target->officer, left, k.incident);
        } else if (target && !k.distant && nearest <= 1.9 && target->unit == k.unit &&
                   harm < 0.45) { // whoever is attacked holds on
            k.officer = target->officer;
            k.resistance = std::max(0.4, k.nerve);
            concludeDecisions(k, "attacked an officer, who took hold of them");
            k.stage = ContactStage::Struggle, k.since = w.now, k.until = w.now + r.between(5, 14);
        }
        return;
    }
    if (k.carries == Carries::Weapon) {
        if (k.nerve < 0.4 && u < 0.25) {
            k.stance = Stance::Yielding, k.shown = false; // puts it down
        } else if (!k.shown) {
            if (u < 0.09 * k.nerve)
                k.shown = true, k.stance = Stance::Holding;
            else if (u > 1 - 0.02 * p.impulse * (contained ? 0.3 : 1))
                k.stance = Stance::Leaving;
        } else if (k.stance != Stance::Menacing) {
            k.stance = Stance::Holding;
            if (u < 0.3 * std::max(0.0, k.nerve - 0.5))
                k.stance = Stance::Menacing;
            else if (u > 1 - 0.02 * p.impulse * (contained ? 0.3 : 1))
                k.stance = Stance::Leaving;
        } else if (k.nerve < 0.66 && u < 0.25) {
            k.stance = Stance::Holding;
        } else if (k.nerve > 0.7 && u < 0.05 * p.impulse) {
            const bool near = std::any_of(k.views.begin(), k.views.end(), [&](const Impression& v) {
                const Place& a = at(w.people, v.officer).body.at;
                return !v.hurt && std::hypot(a.x - c.body.at.x, a.y - c.body.at.y) < 16;
            });
            if (k.distant || near) k.stance = Stance::Attacking, k.rush = w.now;
        }
        return;
    }
    // Somebody without a weapon does not see why anybody should be afraid of them, and mostly shows their hands.
    if (k.shown && u < 0.2) k.shown = false;
    if (k.nerve < 0.62 && u < 0.12)
        k.stance = Stance::Yielding, k.shown = false;
    else if (u > 1 - 0.03 * p.impulse * (contained ? 0.3 : 1))
        k.stance = Stance::Leaving;
    else
        k.stance = Stance::Uneasy;
}

/// Behind the corner of a house, if one is near where none of the officers can see it.
void Simulation::takeCover(PoliceContact& k) {
    if (k.building != kNone) return;
    const Place& me = at(w.civilians, k.civilian).body.at;
    double least = 30;
    for (const auto& b : w.buildings) {
        if (std::hypot(b.x - me.x, b.y - me.y) > 30 + b.width + b.depth) continue;
        for (const double side : {-1.0, 1.0})
            for (const double end : {-1.0, 1.0}) {
                const double u = side * (b.width / 2 + 1), v = end * (b.depth / 2 + 1);
                const double x = b.x + u * std::cos(b.heading) - v * std::sin(b.heading);
                const double y = b.y + u * std::sin(b.heading) + v * std::cos(b.heading);
                const double away = std::hypot(x - me.x, y - me.y);
                if (away >= least || !inSight(me.x, me.y, x, y)) continue;
                const bool open = std::any_of(k.views.begin(), k.views.end(), [&](const Impression& i) {
                    const Place& a = at(w.people, i.officer).body.at;
                    return !i.hurt && inSight(a.x, a.y, x, y);
                });
                if (!open) least = away, k.hiding = true, k.hideX = x, k.hideY = y;
            }
    }
}

/// With several crews there, the most capable of them says who does what. The others mostly follow.
Response Simulation::taskOf(const PoliceContact& k, const std::vector<size_t>& fit, size_t n, size_t speaker) const {
    if (k.coordinator == kNone) return Response::Count;
    const Impression& v = k.views[fit[n]];
    if (fit[n] == speaker) return v.yields ? Response::Count : Response::Talk;
    if (v.yields) return v.officer == k.officer ? Response::Apprehend : Response::Contain;
    if (v.officer == k.coordinator) return Response::Observe;
    if (w.now < v.hears) return v.response; // has not heard it yet
    if (k.order == LeaderOrder::FallBack) return Response::Withdraw;
    return k.order == LeaderOrder::TakeCover || v.danger > 0.6 ? Response::Shelter : Response::Contain;
}

void Simulation::noteDecision(const PoliceContact& k, const Impression& v, Response next, double distance, int colleagues) {
    auto& list = w.society.decisions;
    Decision d;
    d.t = w.now;
    d.officer = v.officer, d.incident = k.incident, d.contact = k.id;
    d.response = next, d.runnerUp = v.response;
    d.armed = v.armed, d.danger = v.danger, d.doubt = v.doubt, d.distance = distance;
    d.bystanders = k.bystanders, d.colleagues = colleagues;
    d.review = next == Response::Defend || (next == Response::Withdraw && k.bystanders > 0);
    // Somebody of little integrity makes a use of force sound more necessary than it was.
    const double honesty = at(w.people, v.officer).integrity;
    d.stated = next == Response::Defend ? clamp01(v.danger + 0.8 * std::max(0.0, 0.65 - honesty)) : v.danger;
    list.push_back(d);
    if (list.size() > kDecisionsKept) { // grave ones stay on file longer
        const auto minor = std::find_if(list.begin(), list.end(), [](const Decision& x) { return !x.review; });
        list.erase(minor == list.end() || list.front().t < w.now - 180 * kDay ? list.begin() : minor);
    }
}

void Simulation::concludeDecisions(const PoliceContact& k, const std::string& outcome) {
    for (auto& d : w.society.decisions)
        if (d.contact == k.id && d.outcome.empty()) d.outcome = outcome;
    const bool well =
        k.stance == Stance::Yielding && !std::any_of(k.views.begin(), k.views.end(), [](auto& v) { return v.hurt; });
    w.society.stats.mistaken += outcome == "gave up; no weapon was found" || outcome == "no danger after all" ||
                                outcome == "the person was hurt; no weapon was found";
    if (!minds()) return;
    for (const auto& v : k.views) {
        Officer& m = mind(v.officer);
        double& known = m.practice[idx(Situation::Danger)];
        known = clamp01(known + 0.04 * (1 - known));
        m.stress = clamp01(m.stress + (well ? 0.02 : 0.12) * (0.5 + m.trait(Trait::Neuroticism)));
        remember(v.officer, well ? MemoryKind::SceneWell : MemoryKind::SceneBadly, well ? 0.5 : -0.6, well ? 0.4 : 0.8, kNone,
                 at(w.incidents, k.incident).district, static_cast<int>(Situation::Danger));
    }
}

void Simulation::standoffStep(PoliceContact& k) {
    Rng& r = w.society.rng;
    Civilian& c = at(w.civilians, k.civilian);
    Place& them = c.body.at;
    const auto finish = [&](const std::string& outcome) {
        const Id person = k.civilian;
        const bool crowd = soul(person).errand == Errand::Assemble;
        concludeDecisions(k, outcome);
        if (k.file != kNone) at(w.society.cases, k.file).next = w.now + kDay;
        endContact(k, outcome);
        if (!crowd) goHome(person);
    };
    if (w.now % 2 == 0) {
        const Stance was = k.stance;
        const bool held = k.shown, hid = k.hiding;
        subjectMoves(k);
        if (k.shown && !held) moment(k, MomentKind::Show, k.officer, true);
        if (k.stance == Stance::Yielding && was != Stance::Yielding)
            moment(k, k.carries == Carries::Weapon ? MomentKind::PutDown : MomentKind::GiveUp, k.officer, true);
        if (w.law.enabled)
            for (auto& s : w.society.supports) {
                if (s.contact != k.id || s.kind != Specialism::Negotiation || s.stage != SupportStage::Working) continue;
                for (const auto& v : k.views)
                    if (v.unit == s.unit && v.response == Response::Talk && v.sees && !v.hurt) s.spoken += 2;
                if (k.stance == Stance::Yielding && was != Stance::Yielding && s.spoken >= 10)
                    ++s.helped, ++w.society.stats.negotiated;
            }
        if (k.hiding && !hid) moment(k, MomentKind::Cover, k.officer, true);
        if (k.stance == Stance::Leaving && was != Stance::Leaving) moment(k, MomentKind::Flee, k.officer, true);
    }
    if (k.stage != ContactStage::Standoff) return schedule(w.now + 1, EventType::ContactStep, k.id);
    if (k.stance == Stance::Yielding) k.hiding = false;
    if (k.stance == Stance::Attacking && !k.distant) { // at the nearest of them
        const Place* goal = nullptr;
        double nearest = 25;
        for (const auto& v : k.views)
            if (const Place& a = at(w.people, v.officer).body.at; !v.hurt && std::hypot(a.x - them.x, a.y - them.y) < nearest)
                nearest = std::hypot(a.x - them.x, a.y - them.y), goal = &a;
        if (goal && nearest > 1.2) {
            if (k.building != kNone)
                strideInside(k.building, k.floor, them, goal->x, goal->y, std::min(3.0, nearest - 1.0));
            else
                walkTo(them, *goal, std::min(3.4, nearest - 1.0));
        }
    }
    if (k.hiding && std::hypot(k.hideX - them.x, k.hideY - them.y) > 0.3) {
        them.heading = std::atan2(k.hideY - them.y, k.hideX - them.x);
        stride(them, k.hideX, k.hideY, 3.2);
    }
    perceive(k);
    if (k.stance == Stance::Leaving) {
        // Nobody runs after somebody who has done nothing, unless they saw a weapon.
        const bool known = std::any_of(k.views.begin(), k.views.end(), [](const Impression& v) { return v.armed > 0.5; });
        if (k.offence == kNone && k.file == kNone && !(k.carries == Carries::Weapon && known)) return finish("walked away");
        if (k.carries == Carries::Weapon && known) threatened(k);
        if (k.building != kNone) throughBack(k);
        k.ran = true, k.shown = false;
        k.stage = ContactStage::Chase, k.since = w.now, k.until = w.now + 4 * kMinute;
        return schedule(w.now + 1, EventType::ContactStep, k.id);
    }
    const Incident& inc = at(w.incidents, k.incident);
    if (k.asked && w.now - k.asked == kRadioDelay && inc.status == IncidentStatus::OnScene && inc.lead != kNone) {
        if (minds())
            if (Scene* s = sceneOf(k.incident)) ++s->requests, s->asked = w.now;
        dispatch(at(w.incidents, k.incident));
    }

    if (std::any_of(k.views.begin(), k.views.end(), [](const Impression& v) { return v.sees && !v.hurt; })) k.seen = w.now;
    if (w.now - std::max(k.seen, k.since) > 2 * kMinute) { // nobody knows where the person is now
        ++w.society.stats.escaped;
        return finish("lost from sight");
    }

    std::vector<size_t> fit;
    Id hurt = kNone;
    for (size_t i = 0; i < k.views.size(); ++i) {
        if (k.views[i].hurt)
            hurt = k.views[i].officer;
        else
            fit.push_back(i);
    }
    if (fit.empty()) return finish("broken off after injuries");
    // The crew that would take the person along. If it cannot go on, another one steps in.
    if (std::none_of(fit.begin(), fit.end(), [&](size_t i) { return k.views[i].unit == k.unit; })) {
        const Id next = at(k.views, static_cast<Id>(fit[0])).unit;
        std::replace(k.helpers.begin(), k.helpers.end(), next, k.unit);
        k.unit = next;
    }
    if (const Impression* v = viewOf(k, k.officer); !v || v->hurt || v->unit != k.unit)
        for (size_t i : fit)
            if (k.views[i].unit == k.unit) k.officer = k.views[i].officer;

    if (k.building != kNone) {
        k.bystanders = 0;
        if (k.asked && w.now - k.asked > kRadioDelay) comeInside(k);
    } else if ((w.now - k.since) % 3 == 0) { // who else is near enough to come to harm
        const bool cleared =
            std::any_of(fit.begin(), fit.end(), [&](size_t i) { return k.views[i].response == Response::Contain; });
        std::vector<Id> leave;
        k.bystanders = 0;
        for (const auto& o : w.civilians) {
            if (o.id == k.civilian || o.inside != kNone || !atLarge(o)) continue;
            double x, y, h;
            bodyPosition(o.body, x, y, h);
            if (std::hypot(x - them.x, y - them.y) > 22 || !inSight(x, y, them.x, them.y)) continue;
            ++k.bystanders;
            Character& p = soul(o.id);
            if (k.shown) p.fear = clamp01(p.fear + 0.02 * (1.4 - o.bravery));
            const double flight = r.uniform();
            if (o.mover != kNone || o.body.at.kind != PlaceKind::Point || inContact(o.id)) continue;
            if (p.errand == Errand::Assemble
                    ? (k.shown || cleared) && flight < 0.05 + 0.3 * p.fear
                    : (p.errand == Errand::None || p.errand == Errand::Flee) && flight < (cleared ? 0.5 : p.fear * 0.3))
                leave.push_back(o.id);
        }
        for (Id o : leave) {
            if (soul(o).errand != Errand::Assemble) {
                goHome(o);
                continue;
            }
            Assembly& a = at(w.society.assemblies, soul(o).task); // those nearby leave the gathering; the others may not notice
            for (auto& m : a.members)
                if (m.civilian == o && m.presence == Presence::Here) leaveAssembly(a, m);
        }
    }

    // The best talker among them speaks.
    size_t speaker = fit[0];
    double words = -1;
    for (size_t i : fit)
        if (const double tact = observerOf(k.views[i].officer).tact - (k.views[i].sees ? 0 : 0.5); tact > words)
            words = tact, speaker = i;

    est::Establishment e(*this);
    if (k.coordinator != kNone &&
        std::none_of(fit.begin(), fit.end(), [&](size_t i) { return k.views[i].officer == k.coordinator; }))
        k.coordinator = kNone;
    if (k.coordinator == kNone && fit.size() >= 3) {
        double most = -1;
        for (size_t i : fit) {
            const Person& p = at(w.people, k.views[i].officer);
            if (const double able = observerOf(p.id).judgement + 0.25 * p.rank; able > most) most = able, k.coordinator = p.id;
        }
        ++w.society.stats.coordinated;
    }
    leadStep(k, fit, sizeOf(k.views) - sizeOf(fit));
    if (k.building == kNone) teamStep(k, fit, speaker, hurt != kNone);
    if (k.stage == ContactStage::Standoff) wantSpecialists(k, fit, speaker);
    if (k.stage != ContactStage::Standoff) return schedule(w.now + 1, EventType::ContactStep, k.id);
    size_t defender = k.views.size();
    for (size_t n = 0; n < fit.size(); ++n) {
        const size_t i = fit[n];
        Impression& v = k.views[i];
        const Place& me = at(w.people, v.officer).body.at;
        const double distance = std::hypot(me.x - them.x, me.y - them.y);
        if (w.now < v.next && !(v.yields && v.response != Response::Apprehend && w.now % 2)) continue;
        threat::Observer o = observerOf(v.officer);
        o.protection = e.protectionOf(v.officer);
        threat::Setting s;
        s.distance = distance;
        s.colleagues = sizeOf(fit) - 1;
        s.bystanders = k.bystanders;
        s.sheltered = v.sheltered, s.speaker = i == speaker, s.asked = k.asked != 0;
        s.hurtColleague = hurt != kNone && std::none_of(fit.begin(), fit.end(),
                                                        [&](size_t j) { return j != i && k.views[j].response == Response::Aid; });
        if (k.coordinator != kNone && k.coordinator != v.officer) {
            s.task = taskOf(k, fit, n, speaker);
            s.lead = 0.3 * observerOf(k.coordinator).judgement * (0.5 + 0.5 * o.duty);
        }
        s.help = k.teamStage == TeamStage::Sent;
        s.means = distance < 40 && e.meansOf(v.officer, false) != kNone;
        const threat::Choice choice = threat::weigh(v, o, s, r);
        v.next = w.now + 2 + static_cast<SimTime>(3 * (1 - o.judgement) + 2 * r.uniform());
        if (choice.response != v.response) {
            noteDecision(k, v, choice.response, distance, s.colleagues);
            w.society.decisions.back().runnerUp = choice.runnerUp;
        }
        v.response = choice.response;
        if (v.response == Response::AskHelp && !k.asked) {
            k.asked = w.now;
            moment(k, MomentKind::AskHelp, v.officer, false);
            send(MessageKind::AssistanceRequest, v.officer, kNone, k.incident);
            log(LogCategory::Incident, 0,
                at(w.people, v.officer).name + " asks for assistance in " +
                    at(w.districts, at(w.incidents, k.incident).district).name + ": a person may be armed.",
                at(w.people, v.officer).agency, k.incident);
        }
        if (v.response == Response::Defend) defender = i;
    }
    if (defender < k.views.size()) {
        defend(k, defender);
        if (k.stage != ContactStage::Standoff) return schedule(w.now + 1, EventType::ContactStep, k.id);
    }

    // Whoever expects the worst has the weapon in the hand; whoever sees it end puts it away.
    for (size_t i : fit) {
        const Impression& v = k.views[i];
        const int64_t me = 4 * int64_t{v.officer} + 2, they = 4 * int64_t{k.civilian} + 1;
        const Firearm* f = firearmOf(me);
        if (!(f && f->drawn) && !v.yields && v.armed > 0.6 && v.danger > 0.3 && v.response != Response::Talk &&
            std::hypot(at(w.people, v.officer).body.at.x - them.x, at(w.people, v.officer).body.at.y - them.y) < kNear) {
            if (const Id item = e.meansOf(v.officer, true); item != kNone && e.firearm(item))
                readyToFire(firearm(me, item), k.id, they);
        } else if (f && f->drawn && (v.yields || v.danger < 0.12)) {
            holster(me, k.id, they);
        }
    }

    // Everybody does what they decided. Nobody walks through walls.
    int away = 0;
    for (size_t n = 0; n < fit.size(); ++n) {
        Impression& v = k.views[fit[n]];
        const Unit& u = at(w.units, v.unit);
        Place& me = at(w.people, v.officer).body.at;
        double vx, vy, vh;
        vehiclePosition(at(w.vehicles, u.vehicle), vx, vy, vh);
        if (k.building == kNone && comesOut(v.officer)) continue;
        if (me.kind != PlaceKind::Point) {
            double x, y, h;
            bodyPosition(at(w.people, v.officer).body, x, y, h);
            me = {PlaceKind::Point, them.id, x, y, h};
        }
        me.id = them.id;
        if (k.building != kNone) {
            away += indoorMoves(k, v, n, hurt);
            continue;
        }
        const double dx = me.x - them.x, dy = me.y - them.y, distance = std::max(0.1, std::hypot(dx, dy));
        double gx = me.x, gy = me.y, pace = 1.6;
        const auto ring = [&](double radius, double turn) {
            const double angle = std::atan2(dy, dx) + turn;
            gx = them.x + radius * std::cos(angle), gy = them.y + radius * std::sin(angle);
        };
        const double near = v.response == Response::Shelter && v.sees
                                ? kBehindCover
                                : kNear; // a corner that hides everything is no place to wait
        if (distance > near && v.response != Response::Withdraw && v.response != Response::Aid) { // still on the way
            v.covers = v.sheltered = v.chosen = false;
            if (Point2 spot; formationSpot(k, fit, v.officer, spot)) { // with the others, whoever falls behind catches up
                const Place slot{PlaceKind::Point, them.id, spot.x, spot.y, them.heading};
                if (const double left = std::hypot(spot.x - me.x, spot.y - me.y); left > 0.3)
                    walkTo(me, slot, std::min(3.6, left));
                if (std::hypot(spot.x - me.x, spot.y - me.y) < 1) me.heading = at(w.people, k.coordinator).body.at.heading;
            } else {
                walkTo(me, them, v.officer == k.coordinator ? leadPace(k, fit) : 3);
            }
            continue;
        }
        // Whoever expects a weapon goes from one thing that gives cover to the next, and looks again as the person moves.
        const bool wary = v.armed > 0.5 && v.danger > 0.2;
        if (!wary || (v.response != Response::Contain && v.response != Response::Shelter && v.response != Response::Observe &&
                      v.response != Response::AskHelp))
            v.chosen = false;
        else if (!v.chosen || (w.now + v.officer) % 4 == 0) {
            Point2 spot;
            if ((v.chosen = coverNear(k, v, spot))) v.x = spot.x, v.y = spot.y;
        }
        switch (v.response) {
        case Response::Talk:
            if (distance < 6 || distance > 10) ring(8, 0);
            break;
        case Response::Observe:
        case Response::AskHelp:
        case Response::Defend:
            if (!v.sees && distance > 5) { // closer, until there is something to see
                walkTo(me, them, 1.6);
                gx = me.x, gy = me.y;
                break;
            }
            if (v.chosen && v.response != Response::Defend) {
                gx = v.x, gy = v.y, pace = 3;
                break;
            }
            if (distance < 8) ring(10, 0);
            if (distance > 22) ring(16, 0);
            break;
        case Response::Contain: // spread out, each on a side of their own
            if (v.chosen) {
                gx = v.x, gy = v.y, pace = 3;
            } else if (k.coordinator != kNone) { // each has a side of their own, and nobody stands behind the person from another
                const Place& lead = at(w.people, k.coordinator).body.at;
                const double row = static_cast<double>(n / 2 + 1) * (fit.size() > 4 ? 0.55 : 0.8);
                const double mine = std::atan2(lead.y - them.y, lead.x - them.x) +
                                    (v.officer == k.coordinator ? 0 : std::min(row, 1.7) * (n % 2 ? 1 : -1));
                const double turn = std::remainder(mine - std::atan2(dy, dx), 6.283185307179586);
                ring(14, std::clamp(turn, -0.12, 0.12));
            } else {
                ring(14, (n % 2 ? 1 : -1) * (distance < 12 || distance > 17 ? 0.12 : 0.05));
            }
            break;
        case Response::Shelter: { // the vehicle between themselves and the person
            pace = 4;
            if (v.chosen) {
                gx = v.x, gy = v.y;
                break;
            }
            const double bx = vx - them.x, by = vy - them.y, far = std::max(0.1, std::hypot(bx, by));
            gx = vx + 2.1 * bx / far - (n % 2 ? 0.9 : -0.9) * by / far,
            gy = vy + 2.1 * by / far + (n % 2 ? 0.9 : -0.9) * bx / far;
            if (std::hypot(gx - me.x, gy - me.y) > 30) ring(distance + 5, 0);
            if (std::hypot(gx - them.x, gy - them.y) > near) gx = me.x, gy = me.y; // not back to where they would come from again
            break;
        }
        case Response::Withdraw:
            ring(kSafeDistance + 6, 0);
            pace = 3.5;
            away += distance > kSafeDistance;
            break;
        case Response::Aid:
            if (hurt != kNone) {
                const Place& mate = at(w.people, hurt).body.at;
                gx = mate.x + 0.8, gy = mate.y;
                pace = 3.5;
            }
            break;
        case Response::Apprehend:
            if (v.officer == k.officer)
                gx = them.x + 1.1 * dx / distance, gy = them.y + 1.1 * dy / distance;
            else if (distance > 4)
                ring(3, 0);
            break;
        default:
            break;
        }
        // The team keeps together: one behind the other, the first behind a shield. Whoever has a reason to do something else
        // does.
        const bool alone = v.response == Response::Defend || v.response == Response::Aid || v.response == Response::Withdraw ||
                           (v.response == Response::Shelter && v.danger > 0.9);
        const bool column = v.unit == k.team && k.teamStage >= TeamStage::Formed && k.stance != Stance::Yielding && !alone;
        if (column) {
            int place = 0;
            for (Id p : at(w.units, k.team).crew) {
                if (p == v.officer) break;
                const Impression* mate = viewOf(k, p);
                place += p != k.teamLead && mate && !mate->hurt;
            }
            if (v.officer == k.teamLead)
                place = 0;
            else
                ++place;
            const Place& first = at(w.people, k.teamLead).body.at;
            const double ax = first.x - them.x, ay = first.y - them.y, far = std::max(0.1, std::hypot(ax, ay));
            const double keep = k.teamStage == TeamStage::Moving ? std::max(1.2, far - 1.1) : std::clamp(far, 15.0, 20.0);
            const double radius = place ? far + 1.0 * place : keep;
            gx = them.x + radius * ax / far, gy = them.y + radius * ay / far;
            pace = place ? 2.4 : k.teamStage == TeamStage::Moving ? 1.0 : 1.8;
        }
        const double left = std::hypot(gx - me.x, gy - me.y);
        // Two or more do not all move at once: some watch the person while the others go, and then the other way round.
        const Response m = v.response;
        const bool inTurn = wary && !column && fit.size() > 1 && left > 1.5 &&
                            (m == Response::Contain || m == Response::Observe || m == Response::AskHelp ||
                             (m == Response::Shelter && (v.sheltered || (distance > 12 && k.stance != Stance::Attacking))) ||
                             (m == Response::Withdraw && distance > 12));
        v.covers = inTurn && static_cast<SimTime>(n % 2) != w.now / 4 % 2;
        if (v.covers) {
            me.heading = std::atan2(them.y - me.y, them.x - me.x);
            continue;
        }
        if (left > 0.25 && inSight(me.x, me.y, gx, gy)) stride(me, gx, gy, std::min(pace, left));
        // Whoever has the weapon in the hand keeps looking at the person, and goes sideways or backwards if need be.
        const Firearm* f = firearmOf(4 * int64_t{v.officer} + 2);
        if (left < 1.5 || v.response == Response::Talk || (f && f->drawn && pace <= 3.2 && v.sees))
            me.heading = std::atan2(them.y - me.y, them.x - me.x);
        v.sheltered = column || (v.response == Response::Shelter || v.chosen ? left < 1.5 : v.sheltered && left < 0.3);
    }
    if (away == sizeOf(fit)) {
        ++w.society.stats.withdrew;
        if (k.bystanders > 0) {
            const Impression& v = k.views[fit[0]];
            Inquiry q;
            q.about = About::Withdrawal;
            q.officer = v.officer, q.civilian = k.civilian, q.incident = k.incident, q.contact = k.id;
            q.truth = v.danger > 0.25 || fit.size() == 1 ? Nature::NoFault : natureOfError(v.officer);
            openInquiry(std::move(q), &k);
        }
        return finish("the crews withdrew");
    }
    // One of them goes up to the person when that seems safe to the officer who does it, and nobody else sees a reason against
    // it.
    Impression* lead = viewOf(k, k.officer);
    const Place& me = at(w.people, k.officer).body.at;
    if (lead && lead->response == Response::Apprehend && std::hypot(me.x - them.x, me.y - them.y) < 1.4) {
        const bool against = std::any_of(fit.begin(), fit.end(), [&](size_t i) { return k.views[i].danger > 0.6; });
        if (!against) {
            k.since = w.now;
            if (k.stance == Stance::Yielding && k.carries == Carries::Weapon &&
                std::any_of(k.views.begin(), k.views.end(), [](const Impression& v) { return v.armed > 0.5; }))
                threatened(k); // they saw it
            if (k.stance == Stance::Yielding && k.purpose == Purpose::Arrest) {
                ++w.society.stats.yielded;
                k.resistance = 0.05;
                concludeDecisions(k, k.carries == Carries::Weapon ? "gave up; a weapon was secured"
                                                                  : "gave up; no weapon was found");
                k.stage = ContactStage::Restrain, k.until = w.now + r.between(8, 16);
            } else if (k.stance == Stance::Yielding || k.carries != Carries::Weapon) {
                concludeDecisions(k, "no danger after all");
                if (k.stance == Stance::Yielding) k.stance = Stance::Calm;
                k.stage = ContactStage::Talk, k.until = w.now + r.between(8, 25);
            } else { // misjudged: there is a weapon, and no will to give up
                threatened(k);
                k.resistance = std::max(0.45, k.nerve);
                concludeDecisions(k, "underestimated; a struggle followed");
                k.stage = ContactStage::Struggle, k.until = w.now + r.between(5, 14);
            }
        }
    }
    schedule(w.now + 1, EventType::ContactStep, k.id);
}

/// The best thing nearby to stand behind: a vehicle with the person on its other side. Short ways first, not too near the person,
/// and not where a colleague already is.
bool Simulation::coverNear(const PoliceContact& k, const Impression& v, Point2& spot) const {
    const Place& me = at(w.people, v.officer).body.at;
    const Place& them = at(w.civilians, k.civilian).body.at;
    double least = 26;
    for (const auto& c : w.vehicles) {
        if (c.mover != kNone || c.place.kind == PlaceKind::None || c.place.kind == PlaceKind::Vehicle) continue;
        if (c.place.kind == PlaceKind::Space && at(parking_->spaces, c.place.id).level != 0) continue;
        double x, y, h;
        vehiclePosition(c, x, y, h);
        const double bx = x - them.x, by = y - them.y, far = std::hypot(bx, by);
        if (std::hypot(x - me.x, y - me.y) > 25 || far < 8 || far > 32) continue;
        for (const double side : {-0.9, 0.9}) {
            const Point2 q{x + (2.1 * bx - side * by) / far, y + (2.1 * by + side * bx) / far};
            double cost = std::hypot(q.x - me.x, q.y - me.y) + 0.8 * std::max(0.0, 14 - far);
            for (const auto& o : k.views) {
                if (o.officer == v.officer || o.hurt) continue;
                const Place& mate = at(w.people, o.officer).body.at;
                const Point2 p = o.chosen ? Point2{o.x, o.y} : Point2{mate.x, mate.y};
                if (std::hypot(p.x - q.x, p.y - q.y) < 1.3) cost += 100;
                // From another side they see more.
                const double turn = std::remainder(
                    std::atan2(p.y - them.y, p.x - them.x) - std::atan2(q.y - them.y, q.x - them.x), 6.283185307179586);
                cost += 3 * std::max(0.0, 1 - std::abs(turn) / 0.6);
            }
            if (cost < least && inSight(me.x, me.y, q.x, q.y) && inSight(q.x, q.y, them.x, them.y)) least = cost, spot = q;
        }
    }
    return least < 26;
}

/// One officer uses equipment against a danger that they perceive. Whether it was there is another matter.
void Simulation::defend(PoliceContact& k, size_t view) {
    Rng& r = w.society.rng;
    Impression& v = k.views[view];
    const Id person = v.officer, incident = k.incident;
    Civilian& c = at(w.civilians, k.civilian);
    const Place& me = at(w.people, person).body.at;
    const double distance = std::hypot(me.x - c.body.at.x, me.y - c.body.at.y);
    if (k.building == kNone && !inSight(me.x, me.y, c.body.at.x, c.body.at.y)) { // one of them has stepped behind a corner
        v.next = w.now + 1, v.response = Response::Observe;
        return;
    }
    est::Establishment e(*this);
    const bool firm = distance > 9 || v.danger > 0.85;
    const Id item = e.meansOf(person, firm, v.danger > 0.85 || distance > 25);
    if (item == kNone) {
        v.response = Response::Shelter;
        return;
    }
    const int64_t self = 4 * int64_t{person} + 2, they = 4 * int64_t{k.civilian} + 1;
    const bool shoots = e.firearm(item);
    if (shoots) {
        Firearm& f = firearm(self, item);
        if (!readyToFire(f, k.id, they)) {
            v.next = std::max(f.ready, w.now + 1); // and then they look again
            if (f.loaded + f.spare <= 0) v.response = Response::Shelter;
            return;
        }
        // The last look. Whoever has judgement sees that somebody has given up in the meantime.
        if ((k.stance == Stance::Yielding || !k.shown) && v.sees && r.chance(0.35 + 0.6 * observerOf(person).judgement)) {
            ++w.society.stats.held;
            v.danger *= 0.4, v.yields |= k.stance == Stance::Yielding;
            v.next = w.now + 2, v.response = Response::Observe;
            return;
        }
    }
    const District& d = at(w.districts, at(w.incidents, incident).district);
    const double effect = e.used(person, item, at(w.incidents, incident), me.x, me.y,
                                 at(w.people, person).name + " uses force against a perceived danger in " + d.name + ".");
    const std::string tool = e.toolOf(item);
    moment(k, MomentKind::Force, person, false, false, tool);
    const bool mild = tool == "conducted_energy_device" || tool == "less_lethal_launcher";
    ++w.society.stats.forceUsed, ++w.society.stats.defended;
    k.force = 2;
    const bool danger = k.carries == Carries::Weapon && (k.stance == Stance::Menacing || k.stance == Stance::Attacking);
    const Nature truth = danger ? Nature::NoFault : natureOfError(person);
    v.next = w.now + (shoots ? 2 : 4);
    log(LogCategory::Incident, 2,
        at(w.people, person).name + " (" + at(w.agencies, at(w.people, person).agency).shortName +
            ") uses force against a person believed to be dangerous in " + d.name + ". The case will be reviewed.",
        at(w.people, person).agency, incident);
    const double luck = r.uniform(), harm = mild ? r.range(0.02, 0.12) : r.range(0.35, 0.95);
    const bool misses = luck > 0.4 + 0.5 * effect - 0.008 * distance;
    if (shoots) {
        const size_t shown = w.society.moments.size() - 1;
        Discharge& x = discharge(firearm(self, item), k.id, incident, they, !misses, tool);
        x.danger = danger, x.believed = k.views[view].danger;
        if (misses) w.society.moments[shown].tx = x.tx, w.society.moments[shown].ty = x.ty;
    }
    if (misses) { // no effect: everybody thinks again
        k.nerve = clamp01(k.nerve + (r.chance(0.5) ? -0.25 : 0.1));
        return;
    }
    w.society.moments.back().effect = true;
    if (!mild && harm < 0.6 && k.wound == 0 && r.chance(k.nerve)) { // hurt, and still on their feet
        k.wound = harm;
        c.body.health = std::max(0.1, c.body.health - harm);
        k.nerve = clamp01(k.nerve + (r.chance(0.6) ? -0.35 : 0.1));
        moment(k, MomentKind::Wounded, person, true, true);
        return;
    }
    moment(k, MomentKind::Fall, person, true, true);
    k.hurt = true, k.shown = false, k.stance = Stance::Yielding, k.nerve = 0;
    const double total = std::min(1.0, harm + 0.5 * k.wound);
    if (k.carries != Carries::Weapon && r.chance(0.5)) planAssembly(d.id, Cause::Policing);
    k.officer = at(w.people, person).unit == k.unit ? person : k.officer;
    Inquiry q; // whenever somebody is hurt this way, there is one
    q.about = About::Force;
    q.officer = person, q.civilian = k.civilian, q.incident = incident, q.contact = k.id;
    q.truth = truth, q.harm = harm, q.complaint = r.chance(1 - 0.7 * c.trust);
    openInquiry(std::move(q), &k);
    concludeDecisions(k, k.carries == Carries::Weapon ? "the person was hurt; a weapon was secured"
                                                      : "the person was hurt; no weapon was found");
    if (mild) {
        c.body.health = std::max(0.3, c.body.health - harm);
        return; // the person goes down and gives up
    }
    // The person needs help now, from those who are there.
    if (k.file == kNone && caseOf(incident) == kNone && k.offence != kNone) openInvestigation(at(w.incidents, incident));
    if (const Id f = k.file != kNone ? k.file : caseOf(incident); f != kNone)
        at(w.society.cases, f).clues.push_back({ClueKind::Witness, k.civilian, 0.6, w.now});
    seize(k);
    k.carries = Carries::Nothing, k.wound = 0;
    k.stage = ContactStage::Aid, k.since = w.now, k.until = w.now + 45 * kMinute;
    moment(k, MomentKind::Aid, k.officer, false);
    newPatient(k.civilian, total, incident);
}

/// Whether somebody at the incident waits for a response team that has been approved.
bool Simulation::teamWanted(Id incident) const {
    return std::any_of(w.society.contacts.rbegin(), w.society.contacts.rend(), [&](const PoliceContact& k) {
        return k.incident == incident && k.stage == ContactStage::Standoff && k.teamStage == TeamStage::Sent && k.team == kNone;
    });
}

/// Those who are there judge whether they need specialists, and the duty officer decides. When the team has come, the one who
/// leads it waits as long as words may help, and then goes forward with the others. Nobody outside gives them orders.
void Simulation::teamStep(PoliceContact& k, const std::vector<size_t>& fit, size_t speaker, bool hurt) {
    if (!w.law.enabled) return;
    Rng& r = w.society.rng;
    Incident& inc = at(w.incidents, k.incident);
    if (!k.teamAsked && k.stance != Stance::Yielding) {
        const Impression* asks = viewOf(k, k.coordinator);
        if (!asks) asks = &k.views[speaker];
        const bool grave = hurt || (asks->armed > 0.7 && asks->danger > 0.3);
        if (!grave || w.now - k.since < 15 || !r.chance(0.04 + 0.12 * observerOf(asks->officer).judgement)) return;
        k.teamAsked = w.now;
        send(MessageKind::AssistanceRequest, asks->officer, kNone, k.incident);
        moment(k, MomentKind::AskHelp, asks->officer, false, false, "team");
        return;
    }
    if (k.teamStage == TeamStage::None && k.teamAsked && w.now - k.teamAsked >= kRadioDelay && inc.lead != kNone) {
        const Agency& ag = at(w.agencies, inc.lead);
        const bool agreed = r.chance(0.6 + 0.35 * effectOf(ag, Policy::Preparedness));
        k.teamStage = agreed ? TeamStage::Sent : TeamStage::Refused;
        log(LogCategory::Incident, 1,
            "The duty officer of the " + ag.shortName +
                (agreed ? " sends a response team to " : " sees no need for a response team in ") +
                at(w.districts, inc.district).name + ".",
            ag.id, k.incident);
        if (!agreed) {
            ++w.society.stats.teamsRefused;
            return;
        }
        dispatch(inc);
        for (Specialism with : {Specialism::Medical, Specialism::Rescue}) askSupport(with, k.incident, k.id, kNone);
        return;
    }
    if (k.teamStage < TeamStage::Sent) return;
    // Is it here, and who leads it?
    double most = -1;
    Id lead = kNone;
    int members = 0;
    for (size_t i : fit) {
        const Impression& v = k.views[i];
        if (!provides(at(w.vehicles, at(w.units, v.unit).vehicle).kind, Capability::Tactical)) continue;
        if (k.team == kNone) k.team = v.unit;
        if (v.unit != k.team) continue;
        ++members;
        if (const double able = observerOf(v.officer).judgement + 0.25 * at(w.people, v.officer).rank +
                                0.6 * est::Establishment(*this).protectionOf(v.officer); // whoever goes first is protected
            able > most)
            most = able, lead = v.officer;
    }
    if (members < 2) { // not here yet, or too few to go on
        if (k.teamStage > TeamStage::Sent) k.teamStage = TeamStage::Sent, k.team = kNone;
        return;
    }
    if (k.teamStage == TeamStage::Sent) {
        k.teamStage = TeamStage::Formed;
        ++w.society.stats.teams;
        moment(k, MomentKind::TeamHere, lead, false);
    }
    if (std::none_of(fit.begin(), fit.end(), [&](size_t i) { return k.views[i].officer == k.teamLead; })) k.teamLead = lead;
    const Impression& v = *viewOf(k, k.teamLead);
    const threat::Observer o = observerOf(k.teamLead);
    if (k.stance == Stance::Yielding || v.yields) return; // whoever stands nearest goes on from here
    const Place &me = at(w.people, k.teamLead).body.at, &them = at(w.civilians, k.civilian).body.at;
    if (k.teamStage == TeamStage::Formed) {
        // Others in danger are a reason to hurry, a person who listens is a reason to wait.
        const bool words = std::any_of(fit.begin(), fit.end(), [&](size_t i) { return k.views[i].response == Response::Talk; });
        const double urge = (0.006 + 0.02 * std::min(1.0, k.bystanders / 3.0) + 0.02 * hurt + 0.02 * v.danger) *
                            (1.4 - o.restraint) * (words ? 0.5 : 1);
        if (std::hypot(me.x - them.x, me.y - them.y) > 26 || !r.chance(urge)) return;
        k.teamStage = TeamStage::Moving;
        ++w.society.stats.teamsMoved;
        moment(k, MomentKind::TeamMoves, k.teamLead, false);
        if (k.unit != k.team) { // from now on the person is theirs
            std::replace(k.helpers.begin(), k.helpers.end(), k.team, k.unit);
            k.unit = k.team;
        }
        k.officer = k.teamLead;
        return;
    }
    if (std::hypot(me.x - them.x, me.y - them.y) > 1.9) return;
    // Within reach. Numbers count, and so does whether the person still wants to fight.
    if (k.carries == Carries::Weapon) threatened(k);
    if (k.purpose != Purpose::Arrest) {
        concludeDecisions(k, "no danger after all");
        k.stage = ContactStage::Talk, k.since = w.now, k.until = w.now + r.between(8, 25);
        k.stance = Stance::Calm;
        return;
    }
    k.resistance = clamp01(std::max(0.25, k.nerve) - 0.08 * members);
    concludeDecisions(k, "taken hold of by a response team");
    k.stage = ContactStage::Struggle, k.since = w.now, k.until = w.now + r.between(4, 10);
}

/// First aid by the crew until somebody from an ambulance takes over.
void Simulation::aidStep(PoliceContact& k) {
    Patient* p = nullptr;
    for (auto& x : w.society.patients)
        if (x.civilian == k.civilian && x.stage != CareStage::Over) p = &x;
    if (!p || p->stage >= CareStage::Treating || w.now >= k.until || at(w.units, k.unit).status != UnitStatus::OnScene) {
        if (p && p->stage >= CareStage::Treating) moment(k, MomentKind::HandOver, k.officer, false);
        return endContact(k, p && p->stage >= CareStage::Treating ? "handed to the ambulance crew" : "care ended");
    }
    Place& me = at(w.people, k.officer).body.at;
    const Place& them = at(w.civilians, k.civilian).body.at;
    me.id = them.id;
    const Point2 goal = beside(them, std::atan2(me.y - them.y, me.x - them.x), 0.8);
    const double left = std::hypot(me.x - them.x, me.y - them.y);
    if (left > 1.6 || !clearOfCars(me.x, me.y))
        stride(me, goal.x, goal.y, 3.5);
    else if (p->stage == CareStage::Waiting)
        p->harm = std::max(0.2, p->harm - 0.0002);
    schedule(w.now + 1, EventType::ContactStep, k.id);
}

} // namespace metro
