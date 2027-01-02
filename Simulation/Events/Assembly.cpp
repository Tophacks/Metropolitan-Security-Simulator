// SPDX-License-Identifier: Apache-2.0
// People who come together for a cause: a rally, sometimes a march, and the way home. To take part is lawful. Everybody has a
// mood and reasons of their own, and only what one person does can be an offence of that person. Disorder is nothing but several
// such acts at the same time; whether it comes to that depends on moods, on friends, and on how the police behave.
#include "Institutions/Fleet.h"
#include "Physics/Crowd.h"
#include "World/Simulation.h"
#include "World/Street.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr int kLargest = 120;
constexpr SimTime kMood = 30;       ///< how often moods are looked at while a crowd stands
constexpr double kMarchPace = 1.05; ///< metres per second at the head
/// Places in arcs around a speaker, front rows first. Returns metres ahead and aside.
Point2 seat(int i) {
    double radius = 3.2;
    for (int row = 0;; ++row, radius += 1.25) {
        const int seats = static_cast<int>(2.4 * radius / 1.05);
        if (i < seats) {
            const double angle = -1.2 + 2.4 * (i + 0.5) / seats;
            return {radius * std::cos(angle), radius * std::sin(angle)};
        }
        i -= seats;
    }
}
} // namespace

/// Somebody calls for an assembly: at a reasonable hour of the next day or two, so that people hear of it.
void Simulation::planAssembly(Id district, Cause cause) {
    Rng& r = w.society.rng;
    const SimTime day = w.now - w.now % kDay;
    const bool later = r.chance(0.3);
    const SimTime clock = r.between(11 * 60, 17 * 60) * kMinute, when = day + (later ? 2 : 1) * kDay + clock;
    schedule(when, EventType::AssemblyCalled, district, static_cast<Id>(cause));
}

Cause Simulation::grievance(Id district) {
    const District& d = at(w.districts, district);
    const double weights[] = {0.3 + 1.6 * std::max(0.0, 0.7 - d.confidence), 0.3 + 2 * std::max(0.0, 1 - w.economyIndex), 0.3,
                              0.35, 0.25};
    double u = w.society.rng.uniform() * (weights[0] + weights[1] + weights[2] + weights[3] + weights[4]);
    for (int k = 0; k < 5; ++k)
        if ((u -= weights[k]) < 0) return static_cast<Cause>(k);
    return Cause::Services;
}

Id Simulation::assemblyOf(Id incident) const {
    for (const auto& a : w.society.assemblies)
        if (a.incident == incident) return a.id;
    return kNone;
}

void Simulation::assemblyCalled(Id district, Cause cause) {
    Society& s = w.society;
    Rng& r = s.rng;
    if (w.weather == Weather::Storm) return;
    for (const auto& a : s.assemblies)
        if (a.phase != AssemblyPhase::Over && a.district == district) return;
    // The street in front of an institution the cause is about, or a shopping street from which they march to one.
    Id target = kNone, start = kNone;
    for (int k = 0; k < 60; ++k) {
        const Building& b = at(w.buildings, r.index(sizeOf(w.buildings)));
        if (b.kind == BuildingKind::Shop && b.district == district && start == kNone) start = b.id;
    }
    double nearest = 1e18;
    for (const auto& b : w.buildings) {
        const bool police = b.kind == BuildingKind::PoliceStation || b.kind == BuildingKind::PoliceHeadquarters;
        if (cause == Cause::Policing || cause == Cause::Safety
                ? !police
                : b.kind != BuildingKind::GovernmentBuilding && b.kind != BuildingKind::PoliceHeadquarters)
            continue;
        const double away = std::hypot(b.x - at(w.districts, district).x, b.y - at(w.districts, district).y);
        if (away < nearest) nearest = away, target = b.id;
    }
    if (target == kNone) target = start;
    if (start == kNone || r.chance(0.45)) start = target;
    if (start == kNone) return;
    const Id street = streetInFront(at(w.buildings, start));
    if (street == kNone || at(w.edges, street).length < 24) return;
    const Edge& e = at(w.edges, street);
    const RoadFoot foot = roadFoot(w, e, at(w.buildings, start).x, at(w.buildings, start).y);
    const double along = std::clamp(foot.along, 12.0, e.length - 12);
    const RoadSpot middle = streetSpot(street, along, 0);

    Assembly a;
    a.id = sizeOf(s.assemblies);
    a.cause = cause;
    a.district = at(w.nodes, e.from).district;
    a.place = {PlaceKind::Point, along < e.length / 2 ? e.from : e.to, middle.x, middle.y, middle.heading};
    a.started = a.since = w.now;
    if (start != target) {
        const Id goal = at(w.buildings, target).node;
        std::vector<Id> best;
        double shortest = 1300;
        for (Id end : {e.to, e.from}) {
            std::vector<Id> path = end == goal ? std::vector<Id>{} : findPath(end, goal, false, false);
            if (path.empty() && end != goal) continue;
            if (!path.empty() && path[0] == street) continue;
            double metres = 0;
            bool fit = true;
            for (Id p : path)
                metres += at(w.edges, p).length,
                    fit &= at(w.edges, p).kind != RoadKind::Highway && at(w.edges, p).kind != RoadKind::Tunnel;
            if (fit && metres < shortest) shortest = metres, best = path, a.from = end == e.to ? e.from : e.to;
        }
        if (a.from != kNone) {
            a.route.push_back(street);
            a.route.insert(a.route.end(), best.begin(), best.end());
            a.head = a.from == e.from ? along : e.length - along;
        }
    }

    // Who comes? Those whom the matter concerns, who live near enough, and above all those whose friends go.
    std::vector<char> goes(w.civilians.size());
    std::vector<Id> coming;
    for (int round = 0; round < 3; ++round)
        for (const auto& c : w.civilians) {
            if (sizeOf(coming) >= kLargest) break;
            if (at(goes, c.id) || !idle(c)) continue;
            double x, y, h;
            bodyPosition(c.body, x, y, h);
            const double away = std::hypot(x - middle.x, y - middle.y);
            if (away > 3500) continue;
            const Character& p = soul(c.id);
            const double matter = cause == Cause::Policing      ? 1 - c.trust
                                  : cause == Cause::LivingCosts ? p.need
                                  : cause == Cause::Safety      ? 0.3 + p.fear
                                                                : 0.45;
            int friends = 0;
            for (const auto& t : p.ties) friends += t.close > 0.2 && at(goes, t.other);
            const double will = 0.28 * p.civic * matter * (1 - away / 4500) * (0.6 + 0.8 * c.bravery) + 0.12 * friends * p.civic;
            if (!r.chance(will)) continue;
            at(goes, c.id) = 1;
            coming.push_back(c.id);
        }
    if (sizeOf(coming) < 8) return; // nobody would notice
    a.organiser = *std::max_element(coming.begin(), coming.end(), [&](Id x, Id y) {
        return soul(x).civic + at(w.civilians, x).bravery < soul(y).civic + at(w.civilians, y).bravery;
    });
    std::swap(coming[0], *std::find(coming.begin(), coming.end(), a.organiser));
    const double heat = 0.45 * std::pow(r.uniform(), 4) +
                        0.3 * std::max(0.0, 0.6 - at(w.districts, a.district).confidence); // how bitter the matter is
    for (Id c : coming) {
        const Character& p = soul(c);
        Attendee m;
        m.civilian = c;
        m.anger = clamp01(0.5 * p.anger + (cause == Cause::Policing ? 0.25 * (1 - at(w.civilians, c).trust) : 0.05) + heat +
                          r.range(0, 0.12));
        m.fear = clamp01(0.5 * p.fear);
        m.commitment = clamp01(0.35 + 0.5 * p.civic + r.range(-0.15, 0.2));
        m.provoker = p.conscience < 0.55 && p.impulse > 0.5 && r.chance(0.3);
        a.members.push_back(m);
    }
    a.ends = w.now + r.between(100, 190) * kMinute;
    const double size = clamp01(0.1 + 0.8 * static_cast<double>(coming.size()) / kLargest);
    s.assemblies.push_back(a);
    ++s.stats.assemblies;

    call_ = {};
    call_.active = true;
    call_.place = a.place;
    const Id incident = createIncident(typeIndex("peaceful_demonstration"), a.district, size, kNone, street);
    call_ = {};
    at(s.assemblies, a.id).incident = incident;
    log(LogCategory::Population, 0,
        "People gather in " + at(w.districts, a.district).name + " for " + kCauseLabels[idx(cause)] +
            (a.route.empty() ? "." : " and plan to march."),
        kNone, incident);
    for (int i = 0; i < sizeOf(coming); ++i) setOut(at(coming, i), standing(a, i), Errand::Assemble, a.id);
    schedule(w.now + kMood, EventType::CrowdStep, a.id);
}

/// Where somebody stands at a rally. The organiser faces the others.
Place Simulation::standing(const Assembly& a, int i) const {
    Point2 q = i == 0 ? Point2{0, 0} : seat(i - 1);
    const double c = std::cos(a.place.heading), n = std::sin(a.place.heading);
    for (int k = 0; k < 6 && !outside(a.place.x + c * q.x - n * q.y, a.place.y + n * q.x + c * q.y); ++k)
        q = k % 2 ? Point2{0.7 * q.x, 0.7 * q.y} : Point2{-q.x, -q.y}; // where a house stands, on the other side or closer
    return {PlaceKind::Point, a.place.id, a.place.x + c * q.x - n * q.y, a.place.y + n * q.x + c * q.y,
            i == 0 ? a.place.heading : std::atan2(-(n * q.x + c * q.y), -(c * q.x - n * q.y))};
}

/// A point of the march, `metres` from its beginning and `aside` from the middle of the road.
RoadSpot Simulation::routeSpot(const Assembly& a, double metres, double aside, Id* node, Id* edge) const {
    Id from = a.from;
    metres = std::max(0.0, metres);
    for (size_t k = 0; k < a.route.size(); ++k) {
        const Edge& e = at(w.edges, a.route[k]);
        const bool on = e.from == from;
        const Id to = on ? e.to : e.from;
        if (metres <= e.length || k + 1 == a.route.size()) {
            metres = std::min(metres, e.length);
            if (node) *node = metres < e.length / 2 ? from : to;
            if (edge) *edge = a.route[k];
            RoadSpot q = streetSpot(a.route[k], on ? metres : e.length - metres, on ? aside : -aside);
            if (!on) q.heading += 3.14159265358979;
            return q;
        }
        metres -= e.length;
        from = to;
    }
    return {a.place.x, a.place.y, 0, a.place.heading};
}

void Simulation::assemblyArrived(Id assembly, Id civilian) {
    Assembly& a = at(w.society.assemblies, assembly);
    for (int i = 0; i < sizeOf(a.members); ++i) {
        Attendee& m = at(a.members, i);
        if (m.civilian != civilian) continue;
        if (a.phase >= AssemblyPhase::March) break; // too late
        m.presence = Presence::Here;
        Place& me = at(w.civilians, civilian).body.at;
        me = freeSpot(standing(a, i), me);
        int here = 0;
        for (const auto& k : a.members) here += k.presence == Presence::Here;
        a.peak = std::max(a.peak, here);
        if (here >= 15 && a.closed == kNone) { // they fill the street
            Id street = at(w.incidents, a.incident).edge;
            if (street != kNone) closeEdge(street), a.closed = street;
        }
        return;
    }
    goHome(civilian);
}

/// Somebody leaves the assembly without deciding to: hurt, or taken away.
void Simulation::assemblyLost(Id assembly, Id civilian) {
    if (assembly == kNone) return;
    Assembly& a = at(w.society.assemblies, assembly);
    for (auto& m : a.members)
        if (m.civilian == civilian) {
            m.presence = Presence::Left;
            (at(w.civilians, civilian).state == CivilianState::Custody ? a.arrests : a.hurt) += 1;
        }
}

void Simulation::leaveAssembly(Assembly& a, Attendee& m) {
    if (m.presence == Presence::Left) return;
    const bool here = m.presence == Presence::Here;
    m.presence = Presence::Left;
    Character& p = soul(m.civilian);
    if (p.errand != Errand::Assemble || p.task != a.id) return;
    if (here) {
        recallPerson(m.civilian, RecallKind::Assembly, a.organiser, 0.3 + 0.3 * m.fear);
        p.anger = lerp(p.anger, m.anger, 0.5), p.fear = lerp(p.fear, m.fear, 0.5);
    }
    goHome(m.civilian);
}

void Simulation::crowdStep(Id id) {
    Society& s = w.society;
    if (at(s.assemblies, id).phase == AssemblyPhase::Over) return;
    int here = 0, coming = 0;
    {
        Assembly& a = at(s.assemblies, id);
        for (auto& m : a.members) {
            const Character& p = soul(m.civilian);
            if (m.presence != Presence::Left && (p.errand != Errand::Assemble || p.task != id)) m.presence = Presence::Left;
            here += m.presence == Presence::Here, coming += m.presence == Presence::Coming;
        }
        const SimTime spent = w.now - a.since;
        const auto next = [&](AssemblyPhase phase) { a.phase = phase, a.since = w.now; };
        switch (a.phase) {
        case AssemblyPhase::Arriving:
            if ((coming == 0 && here) || spent > 35 * kMinute) next(AssemblyPhase::Rally);
            break;
        case AssemblyPhase::Rally:
            if (w.now >= a.ends) {
                next(AssemblyPhase::Dispersing);
            } else if (!a.route.empty() && spent > 25 * kMinute && !a.orderedToLeave) {
                for (auto& m : a.members)
                    if (m.presence == Presence::Coming) leaveAssembly(a, m);
                next(AssemblyPhase::March);
                // Crews drive ahead to where the march will end.
                Id node = kNone;
                double whole = 0;
                for (Id e : a.route) whole += at(w.edges, e).length;
                const RoadSpot q = routeSpot(a, whole - 14, 0, &node);
                a.place = {PlaceKind::Point, node, q.x, q.y, q.heading + 3.14159265358979};
                Incident& inc = at(w.incidents, a.incident);
                inc.node = node;
                for (auto& spot : s.spots)
                    if (spot.incident == a.incident) spot.place = a.place;
                for (Id u : std::vector<Id>(inc.units))
                    if (at(w.units, u).status == UnitStatus::OnScene && !engaged(u) && fitToGo(u))
                        sendUnit(u, node, UnitStatus::Responding);
            }
            break;
        case AssemblyPhase::March: {
            double whole = 0;
            for (Id e : a.route) whole += at(w.edges, e).length;
            if (a.head >= whole - 14) {
                next(AssemblyPhase::Rally);
                a.route.clear();
                a.ends = std::max(a.ends, w.now + 25 * kMinute);
            } else if (spent > 90 * kMinute || a.orderedToLeave) {
                next(AssemblyPhase::Dispersing);
            }
            break;
        }
        default:
            break;
        }
        if (!here && !coming) {
            a.phase = AssemblyPhase::Over;
            if (a.closed != kNone) openEdge(a.closed), a.closed = kNone;
            return;
        }
    }
    if (w.now - at(s.assemblies, id).felt >= kMood) {
        at(s.assemblies, id).felt = w.now;
        moods(id);
    }
    Assembly& a = at(s.assemblies, id);
    if (a.phase == AssemblyPhase::March) {
        march(a);
        schedule(w.now + 1, EventType::CrowdStep, id);
    } else {
        // Those who stood elsewhere, after a march, walk to their places.
        std::vector<physics::Walker> crowd;
        std::vector<int> who;
        bool moving = false;
        for (int i = 0; i < sizeOf(a.members); ++i) {
            const Attendee& m = at(a.members, i);
            if (m.presence != Presence::Here || inContact(m.civilian)) continue;
            const Place& p = at(w.civilians, m.civilian).body.at;
            const Place q = standing(a, i);
            const double dx = q.x - p.x, dy = q.y - p.y, away = std::hypot(dx, dy);
            physics::Walker k;
            k.x = p.x, k.y = p.y, k.vx = m.vx, k.vy = m.vy;
            if (away > 0.35) {
                const double speed = std::min(1.3, away);
                k.wantX = dx / away * speed, k.wantY = dy / away * speed;
                moving = true;
            }
            crowd.push_back(k);
            who.push_back(i);
        }
        if (moving && a.phase != AssemblyPhase::Dispersing && w.now - a.since < 6 * kMinute) {
            walkCrowd(a, crowd, who);
            schedule(w.now + 1, EventType::CrowdStep, id);
        } else {
            schedule(w.now + kMood, EventType::CrowdStep, id);
        }
    }
}

/// One second of walking among each other.
void Simulation::walkCrowd(Assembly& a, std::vector<physics::Walker>& crowd, const std::vector<int>& who) {
    // They walk around the crews, who stay where their work is.
    const Place& first = who.empty() ? a.place : at(w.civilians, at(a.members, who[0]).civilian).body.at;
    const auto stands = [&](const Body& b) {
        if (b.mover != kNone || b.at.kind != PlaceKind::Point || std::hypot(b.at.x - first.x, b.at.y - first.y) > 120) return;
        physics::Walker k;
        k.x = b.at.x, k.y = b.at.y, k.still = true;
        crowd.push_back(k);
    };
    for (const auto& p : w.people) stands(p.body);
    for (const auto& c : w.society.contacts)
        if (c.stage != ContactStage::Over && c.stage != ContactStage::Transport) stands(at(w.civilians, c.civilian).body);
    for (int k = 0; k < 2; ++k) physics::stepCrowd(crowd, 0.5);
    for (size_t k = 0; k < who.size(); ++k) {
        Attendee& m = at(a.members, who[k]);
        Place& p = at(w.civilians, m.civilian).body.at;
        m.vx = crowd[k].vx, m.vy = crowd[k].vy;
        p.id = a.place.id;
        p.x = crowd[k].x, p.y = crowd[k].y;
        if (std::hypot(m.vx, m.vy) > 0.25)
            p.heading = std::atan2(m.vy, m.vx);
        else if (a.phase != AssemblyPhase::March)
            p.heading = standing(a, who[k]).heading;
    }
}

void Simulation::march(Assembly& a) {
    std::vector<physics::Walker> crowd;
    std::vector<int> who;
    double behind = 0;
    int rank = 0;
    Id street = kNone;
    routeSpot(a, a.head, 0, nullptr, &street);
    const double wide = std::min(2.6, std::max(1.2, roadWidth(at(w.edges, street)) / 2 - 1.5));
    const int abreast = std::max(3, static_cast<int>(2 * wide / 1.1) + 1);
    std::vector<Id> nodes;
    for (int i = 0; i < sizeOf(a.members); ++i) {
        const Attendee& m = at(a.members, i);
        if (m.presence != Presence::Here || inContact(m.civilian)) continue;
        const Place& p = at(w.civilians, m.civilian).body.at;
        const int row = rank / abreast, column = rank % abreast;
        ++rank;
        Id node = kNone;
        const RoadSpot q = routeSpot(a, a.head - 1.5 * row, -wide + 2 * wide * column / (abreast - 1), &node);
        double dx = q.x - p.x, dy = q.y - p.y;
        const double away = std::hypot(dx, dy), speed = std::min(1.6, 0.9 * away);
        physics::Walker k;
        k.x = p.x, k.y = p.y, k.vx = m.vx, k.vy = m.vy;
        if (away > 3 && !inSight(p.x, p.y, q.x, q.y)) { // catching up after something held them: round the houses
            Place ahead = p;
            walkTo(ahead, {PlaceKind::Point, node, q.x, q.y}, 1);
            dx = ahead.x - p.x, dy = ahead.y - p.y;
        }
        if (const double far = std::hypot(dx, dy); far > 0.05) k.wantX = dx / far * speed, k.wantY = dy / far * speed;
        if (row < 3) behind = std::max(behind, away);
        crowd.push_back(k);
        who.push_back(i);
        nodes.push_back(node);
    }
    if (behind < 4) a.head += kMarchPace; // the front waits for those who fell back
    walkCrowd(a, crowd, who);
    for (size_t k = 0; k < who.size(); ++k) at(w.civilians, at(a.members, who[k]).civilian).body.at.id = nodes[k];
    if (street != a.closed) { // traffic is held only on the road they are on
        if (a.closed != kNone) openEdge(a.closed);
        closeEdge(street);
        a.closed = street;
    }
}

/// Half a minute of moods, decisions to go, and now and then somebody who breaks the law.
void Simulation::moods(Id id) {
    Society& s = w.society;
    Rng& r = s.rng;
    std::vector<Id> crews;
    std::vector<std::pair<Id, OffenceKind>> acts;
    {
        Assembly& a = at(s.assemblies, id);
        const Incident& inc = at(w.incidents, a.incident);
        const Scene* scene = sceneOf(a.incident);
        const double tension = scene ? scene->tension : 0.25;
        const bool dialogue = scene && scene->approach == Approach::Dialogue, firm = scene && scene->approach == Approach::Firm;
        for (const auto& u : w.units) {
            if (u.status != UnitStatus::OnScene || u.incident == kNone || !at(w.agencies, u.agency).can[idx(Capability::Patrol)])
                continue;
            if (u.incident == a.incident || at(w.incidents, u.incident).parent == a.incident) crews.push_back(u.id);
        }
        std::vector<std::pair<double, double>> spots(a.members.size());
        std::vector<double> anger(a.members.size()), fear(a.members.size());
        for (size_t i = 0; i < a.members.size(); ++i) {
            const Attendee& m = a.members[i];
            const Place& p = at(w.civilians, m.civilian).body.at;
            spots[i] = {p.x, p.y};
            anger[i] = m.anger, fear[i] = m.fear;
        }
        int here = 0, unlawful = 0;
        for (const auto& m : a.members) here += m.presence == Presence::Here, unlawful += m.unlawful > 0;
        for (size_t i = 0; i < a.members.size(); ++i) {
            Attendee& m = a.members[i];
            if (m.presence != Presence::Here) {
                if (m.presence == Presence::Coming && a.phase == AssemblyPhase::Dispersing) leaveAssembly(a, m);
                continue;
            }
            if (inContact(m.civilian)) continue;
            const Civilian& c = at(w.civilians, m.civilian);
            const Character& p = soul(m.civilian);
            // Moods pass between people who stand close, and more easily between friends.
            double weight = 0, angry = 0, afraid = 0;
            for (size_t k = 0; k < a.members.size(); ++k) {
                if (k == i || a.members[k].presence != Presence::Here) continue;
                const double away = std::hypot(spots[k].first - spots[i].first, spots[k].second - spots[i].second);
                if (away > 5) continue;
                const double near = 1 - away / 6 + (a.members[k].provoker ? 1.5 : 0);
                weight += near, angry += near * anger[k], afraid += near * fear[k];
            }
            if (weight > 0) {
                // Shared anger feeds itself once it passes a certain level; below that, company calms.
                m.anger = lerp(m.anger, angry / weight, 0.06 * (0.5 + p.impulse)) + 0.02 * std::max(0.0, angry / weight - 0.3);
                m.fear = lerp(m.fear, afraid / weight, 0.06);
            }
            const double police = crews.empty() ? 0 : (firm ? 0.022 : dialogue ? -0.014 : 0) + 0.012 * (tension - 0.35);
            m.anger = clamp01(m.anger + police * (1.3 - c.trust) + (m.provoker ? 0.012 : 0) - 0.004 * (0.4 + p.conscience) +
                              (a.orderedToLeave ? 0.004 * p.impulse : 0));
            m.fear = clamp01(m.fear + (firm ? 0.008 : -0.004) +
                             0.02 * std::min(1.0, 4.0 * unlawful / std::max(1, here)) * (1.2 - c.bravery));
            m.commitment = clamp01(m.commitment - 0.0022);

            // To go or to stay. The way home begins with one's own decision, also after an announcement.
            double go = 0.0015 + 0.1 * std::max(0.0, m.fear - c.bravery) + (m.commitment < 0.1 ? 0.03 : 0);
            if (a.phase == AssemblyPhase::Dispersing) go += 0.1 + 0.1 * (1 - m.anger);
            if (a.orderedToLeave) go += 0.05 + 0.1 * c.trust;
            if (r.chance(go)) {
                leaveAssembly(a, m);
                continue;
            }
            // Very few ever cross the line, and what they do is theirs alone.
            const double pull =
                m.anger * (0.6 + p.impulse) + (m.provoker ? 0.15 : 0) - 0.55 * p.conscience - 0.1 * std::max(0.0, 0.5 - tension);
            if (pull > 0 && m.unlawful < 3 && r.chance(0.07 * pull)) {
                const double u = r.uniform();
                acts.push_back({m.civilian, u < 0.5    ? OffenceKind::Vandalism
                                            : u < 0.85 ? OffenceKind::Disorder
                                                       : OffenceKind::Assault});
                ++m.unlawful, ++a.unlawful;
            }
        }
        // Several offenders at the same time are disorder. The others remain what they are: people at an assembly.
        if (!a.disorder && unlawful >= std::max(3, here / 25)) {
            a.disorder = true;
            ++s.stats.disorderly;
            // Whether everybody is asked to leave is for the agency in charge. A restrained one deals with the offenders only.
            const double restraint = effectOf(at(w.agencies, inc.lead), Policy::ForceRestraint);
            const Official* o = chief(at(w.agencies, inc.lead));
            a.orderedToLeave = r.chance(clamp01(0.75 - 0.6 * restraint + (o ? 0.2 * (0.5 - o->crisis) : 0)));
            if (w.law.enabled && a.orderedToLeave) {
                // The commander estimates how many take part in it. Not every one of them asks what the law says.
                const double least = lawful("dispersal_share", 0), share = static_cast<double>(unlawful) / std::max(1, here);
                const double seems = share * std::exp(w.law.rng.normal(0.1, 0.35)), heeds = w.law.rng.uniform();
                if (seems < least && heeds < 0.55 + 0.45 * (o ? o->integrity : 0.5)) a.orderedToLeave = false;
                if (a.orderedToLeave && share < least)
                    breach("dispersal_share", inc.lead, kNone, a.incident,
                           "told a whole assembly to leave because of a few of those at it");
            }
            log(LogCategory::Incident, 1,
                at(w.agencies, inc.lead).shortName +
                    (a.orderedToLeave ? " asks everybody at the assembly in "
                                      : " acts against individual offenders and lets the assembly go on in ") +
                    at(w.districts, a.district).name + (a.orderedToLeave ? " to leave." : "."),
                inc.lead, a.incident);
        }
    }
    for (const auto& [civilian, kind] : acts) unlawfulAct(id, civilian, kind);

    // Officers speak with those who are upset, and stop those whom they have seen.
    for (Id crew : crews) {
        if (engaged(crew) || at(w.units, crew).crew.empty()) continue;
        Assembly& a = at(s.assemblies, id);
        double x, y, h;
        bodyPosition(at(w.people, at(w.units, crew).crew[0]).body, x, y, h);
        const auto close = [&](const Attendee& m) {
            const Place& p = at(w.civilians, m.civilian).body.at;
            return m.presence == Presence::Here && std::hypot(p.x - x, p.y - y) < 70;
        };
        Id offence = kNone;
        for (const auto& o : s.offences)
            if (o.assembly == id && o.stage == OffenceStage::Done && !o.solved && w.now - o.t < 25 * kMinute)
                for (const auto& m : a.members)
                    if (m.civilian == o.offender && close(m)) offence = o.id;
        if (offence != kNone && r.chance(0.35)) {
            offenceKnown(offence);
            const Offence& o = at(s.offences, offence);
            startContact(crew, o.offender,
                         o.kind == OffenceKind::Disorder && o.severity < 0.3 ? Purpose::Settle : Purpose::Arrest, o.incident,
                         offence);
            continue;
        }
        const Scene* scene = sceneOf(a.incident);
        if (!scene || scene->approach != Approach::Dialogue || !r.chance(0.05)) continue;
        Attendee* upset = nullptr;
        for (auto& m : a.members)
            if (close(m) && !m.talkedTo && !m.unlawful && (!upset || m.anger > upset->anger)) upset = &m;
        if (!upset) continue;
        upset->talkedTo = true;
        upset->anger = clamp01(upset->anger - 0.12 * at(w.civilians, upset->civilian).trust);
        startContact(crew, upset->civilian, Purpose::Settle, a.incident, kNone);
    }
}

void Simulation::unlawfulAct(Id assembly, Id civilian, OffenceKind kind) {
    Society& s = w.society;
    Rng& r = s.rng;
    const Assembly& a = at(s.assemblies, assembly);
    Offence o;
    o.kind = kind;
    o.offender = civilian;
    o.assembly = assembly;
    o.district = a.district;
    o.place = outdoors(at(w.civilians, civilian).body);
    o.severity = r.range(0.1, 0.6);
    if (kind == OffenceKind::Assault) { // against somebody next to them
        double nearest = 4;
        for (const auto& m : a.members) {
            if (m.presence != Presence::Here || m.civilian == civilian) continue;
            const Place& p = at(w.civilians, m.civilian).body.at;
            if (const double away = std::hypot(p.x - o.place.x, p.y - o.place.y); away < nearest)
                nearest = away, o.victim = m.civilian;
        }
        if (o.victim == kNone) o.kind = OffenceKind::Disorder;
    }
    if (o.kind == OffenceKind::Vandalism) {
        double nearest = 60;
        for (Id b : at(w.districts, a.district).buildings) {
            const Building& k = at(w.buildings, b);
            if (const double away = std::hypot(k.x - o.place.x, k.y - o.place.y); away < nearest) nearest = away, o.building = b;
        }
    }
    o.id = sizeOf(s.offences);
    s.offences.push_back(o);
    offenceAct(o.id);
}

/// The incident of an assembly lasts as long as the assembly does, and so does the disorder at it.
bool Simulation::assemblyHolds(Incident& inc) {
    for (const auto& a : w.society.assemblies)
        if (a.phase != AssemblyPhase::Over &&
            (a.incident == inc.id || (a.incident == inc.parent && def(inc).key == "civil_disturbance"))) {
            for (double& left : inc.work) left = std::max(left, 20.0);
            return true;
        }
    return false;
}

} // namespace metro
