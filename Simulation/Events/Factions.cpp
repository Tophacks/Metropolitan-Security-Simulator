// SPDX-License-Identifier: Apache-2.0
// Conflicts between groups. How two groups stand to each other changes from day to day; some never quarrel, some meet to have it
// out, and what happens there to these people is what the next days follow from. Everybody who takes part decides alone, second
// by second, from their own temper and from what they see of the others. The city goes on meanwhile.
#include "Establishment/Establishment.h"
#include "Institutions/Fleet.h"
#include "Intelligence/Threat.h"
#include "World/Identity.h"
#include "World/Simulation.h"

#include <algorithm>
#include <cmath>

namespace metro {

namespace {
constexpr double kOpen = -0.5, kTense = -0.3; ///< how two groups stand to each other, from -1 to 1
constexpr SimTime kWaiting = 50 * kMinute, kLongest = 25 * kMinute;
constexpr double kApart = 14; ///< metres between the two when they face each other
constexpr size_t kNotesKept = 24;
constexpr double kDown = 0.45;

double readiness(const CrimeNetwork& n, int free) { return n.morale * (1 - 0.7 * n.fatigue) * std::min(1.0, free / 3.0); }
} // namespace

// --- Members ------------------------------------------------------------------------------------------------------------------

/// Whoever others follow: a strong will, not many scruples, and ties within the group.
Id Simulation::groupLeader(const CrimeNetwork& n) const {
    Id found = kNone;
    double most = -1;
    for (Id c : n.members) {
        if (!atLarge(at(w.civilians, c))) continue;
        const Character& p = at(w.society.people, c);
        double x = 1 - p.conscience + 0.4 * p.impulse + 0.1 * at(w.civilians, c).bravery;
        for (const auto& t : p.ties)
            if (std::count(n.members.begin(), n.members.end(), t.other)) x += 0.2 * t.close;
        if (x > most) most = x, found = c;
    }
    return found;
}

/// A member is gone for good. Those who are left remember it, and look for somebody to follow.
void Simulation::memberLost(Id civilian) {
    Character& p = soul(civilian);
    if (p.network == kNone || !w.law.enabled) return;
    CrimeNetwork& n = at(w.regional.networks, p.network);
    const auto i = std::find(n.members.begin(), n.members.end(), civilian);
    if (i == n.members.end()) return;
    n.members.erase(i);
    ++n.dead;
    n.morale = clamp01(n.morale - 0.12);
    for (Id c : n.members) soul(c).anger = clamp01(soul(c).anger + 0.25);
    for (auto& f : w.society.feuds) // somebody has to answer for it
        if ((f.a == p.network || f.b == p.network) && f.last && w.now - f.last < 3 * kDay)
            f.relation = std::max(-1.0, f.relation - 0.25), feudNote(f, "a member of one side has died");
    p.network = kNone;
}

void Simulation::feudNote(Feud& f, const std::string& text) {
    if (f.notes.size() >= kNotesKept) f.notes.erase(f.notes.begin());
    f.notes.push_back({w.now, text});
}

/// Where it has not been safe lately, some residents look for another place to live. They take their lives with them, and the
/// street has fewer people in it.
void Simulation::residentsMove() {
    Society& s = w.society;
    if (!w.law.enabled) return;
    std::vector<Point2> places;
    for (const auto& c : s.clashes)
        if (c.loud && w.now - c.called < 2 * kDay) places.push_back({c.x, c.y});
    for (const auto& d : s.discharges)
        if (w.now - d.t < 2 * kDay) places.push_back({d.x, d.y});
    if (places.empty()) return;
    std::vector<int> left(w.districts.size());
    for (auto& c : w.civilians) {
        const Building& b = at(w.buildings, c.home);
        if (std::none_of(places.begin(), places.end(), [&](const Point2& p) { return std::hypot(p.x - b.x, p.y - b.y) < 150; }))
            continue;
        const double will = s.plots.uniform();
        const Id like = s.plots.index(sizeOf(w.civilians)); // where others live there are homes
        const Id home = at(w.civilians, like).home;
        const Building& n = at(w.buildings, home);
        if (will > 0.03 * (1.4 - c.bravery) + 0.12 * std::max(0.0, soul(c.id).fear - 0.4) || !idle(c) ||
            n.district == b.district || at(w.districts, n.district).confidence < at(w.districts, b.district).confidence - 0.05)
            continue;
        ++at(left, b.district), ++s.stats.movedAway;
        c.home = home;
        goHome(c.id);
    }
    for (const auto& d : w.districts)
        if (const int n = at(left, d.id); n > 1)
            log(LogCategory::Incident, 1,
                std::to_string(n) + " residents have moved away from " + d.name + " after shots or fighting there.", kNone,
                kNone);
}

/// How the groups stand to each other today, and whether two of them meet.
void Simulation::feudsDay() {
    Society& s = w.society;
    if (!w.law.enabled) return;
    Rng& r = s.plots;
    auto& nets = w.regional.networks;
    const auto street = [&](Id n) { return n != s.external && n != s.radical; };
    if (s.feuds.empty())
        for (Id a = 0; a < sizeOf(nets); ++a)
            for (Id b = a + 1; b < sizeOf(nets); ++b)
                if (street(a) && street(b)) {
                    Feud f;
                    f.id = sizeOf(s.feuds), f.a = a, f.b = b;
                    f.relation = r.range(-0.62, 0.6);
                    f.since = w.now;
                    s.feuds.push_back(f);
                }
    const ProfileDef& often = w.scenario.tuning.frequency();
    std::vector<int> free;
    for (auto& n : nets) {
        int k = 0;
        for (Id c : n.members) k += atLarge(at(w.civilians, c)) && at(w.civilians, c).body.health > 0.5;
        free.push_back(k);
        n.fatigue *= 0.88;
        n.morale = lerp(n.morale, 0.45 + 0.3 * n.influence, 0.06);
        const bool led =
            n.leader != kNone && std::count(n.members.begin(), n.members.end(), n.leader) && atLarge(at(w.civilians, n.leader));
        if (led) continue;
        const bool had = n.leader != kNone;
        n.leader = groupLeader(n);
        if (had) n.morale = clamp01(n.morale - 0.08), ++n.successions;
    }
    if (often.feuds > 0)
        for (Id n = 0; n < sizeOf(nets); ++n) { // more join, and more is to be had
            CrimeNetwork& g = at(nets, n);
            const double arms = r.uniform(), joins = r.uniform();
            if (!street(n)) continue;
            if (arms < 0.12 * often.feuds) g.arms = std::min(5, g.arms + 1);
            if (joins > 0.5 * often.feuds || g.members.empty() || at(free, n) >= 3 + often.most) continue;
            Id who = kNone; // one of those who think as they do
            double most = 0.35;
            for (int k = 0; k < 40; ++k) {
                const Id c = r.index(sizeOf(w.civilians));
                const Character& p = soul(c);
                if (p.network != kNone || !atLarge(at(w.civilians, c))) continue;
                if (const double like = 0.5 * p.impulse + 0.4 * p.anger + 0.3 * p.need - 0.5 * p.conscience; like > most)
                    most = like, who = c;
            }
            if (who == kNone) continue;
            soul(who).network = n, g.members.push_back(who);
            for (const Id m : {g.leader, at(g.members, r.index(sizeOf(g.members)))})
                if (m != kNone && m != who) soul(who).ties.push_back({m, 0.5}), soul(m).ties.push_back({who, 0.5});
            ++g.joined, ++s.stats.joinedGroups;
        }
    for (auto& f : s.feuds) {
        CrimeNetwork &a = at(nets, f.a), &b = at(nets, f.b);
        const double mood = r.normal(0, 0.02), wish = r.uniform(), hour = r.range(11, 23);
        const bool trade = f.relation > 0.1 && a.funds > 500 && b.funds > 500;
        f.relation = std::clamp(f.relation + mood + 0.008 * trade - 0.004 * (a.influence + b.influence > 1.1), -1.0, 1.0);
        if (often.feuds > 0) f.relation = std::max(-0.95, f.relation - 0.2 * often.feuds);
        const double weakest = std::min(readiness(a, at(free, f.a)), readiness(b, at(free, f.b)));
        const auto turn = [&](FeudStage stage, const char* what) {
            f.stage = stage, f.since = w.now;
            feudNote(f, what);
        };
        switch (f.stage) {
        case FeudStage::Peace:
            if (f.relation < kTense) turn(FeudStage::Tense, "the two groups quarrel over territory");
            break;
        case FeudStage::Tense:
            if (f.relation < kOpen)
                turn(FeudStage::Open, "it becomes an open conflict"), ++s.stats.feuds;
            else if (f.relation > kTense + 0.08)
                turn(FeudStage::Peace, "the quarrel is settled");
            break;
        case FeudStage::Truce:
            if (w.now < f.until) break;
            if (f.relation < kOpen && weakest > 0.25)
                turn(FeudStage::Open, "the truce is over");
            else if (f.relation > kOpen)
                turn(FeudStage::Tense, "the truce holds, and both keep to themselves");
            break;
        case FeudStage::Open:
            if (weakest < 0.16 || (std::max(a.fatigue, b.fatigue) > 0.55 && wish < 0.3)) { // one of them cannot go on
                f.until = w.now + static_cast<SimTime>(static_cast<double>(r.between(6, 18) * kDay) * (1 - 0.8 * often.feuds));
                f.relation = std::min(-0.32, f.relation + r.range(0.1, 0.35));
                turn(FeudStage::Truce, "one side can no longer go on, and both agree on a truce");
                ++s.stats.truces;
            } else if (f.relation > kOpen + 0.05) {
                turn(FeudStage::Tense, "both sides pull back");
            } else if (wish < 0.2 + 0.7 * weakest * -f.relation + 0.5 * often.feuds && at(free, f.a) > 1 && at(free, f.b) > 1) {
                schedule(w.now - w.now % kDay + static_cast<SimTime>(hour * static_cast<double>(kHour)), EventType::ClashPlanned,
                         f.id);
            } else if (often.reprisals > 0 && r.chance(often.reprisals)) { // no meeting: they look for one of the others alone
                const bool turned = r.chance(0.5);
                const CrimeNetwork& target = turned ? a : b;
                if (target.members.empty()) break;
                const Id victim = at(target.members, r.index(sizeOf(target.members)));
                const Id district = at(w.buildings, at(w.civilians, victim).home).district;
                if (offend(OffenceKind::Assault, district, r.range(0.6, 0.95), turned ? f.b : f.a, victim) == kNone) break;
                ++s.stats.reprisals;
                feudNote(f, "one side goes for a member of the other");
            }
            break;
        default:
            break;
        }
    }
}

// --- A meeting that goes wrong, or does not -----------------------------------------------------------------------------------

/// Both leaders call those whom they trust to come. Not everybody does.
void Simulation::clashPlanned(Id feud) {
    Society& s = w.society;
    Rng& r = s.plots;
    Feud& f = at(s.feuds, feud);
    if (f.stage != FeudStage::Open || f.clash != kNone) return;
    Clash c;
    c.id = sizeOf(s.clashes), c.feud = feud, c.since = c.called = w.now;
    const bool turned = r.uniform() < 0.5;
    const Id host = turned ? f.a : f.b;
    for (const Id n : {f.a, f.b}) {
        const CrimeNetwork& g = at(w.regional.networks, n);
        const int most = r.between(2, w.scenario.tuning.frequency().most);
        int come = 0;
        for (Id m : g.members) {
            const double will = r.uniform();
            const Character& p = soul(m);
            if (come >= most || !idle(at(w.civilians, m)) || (m != g.leader && will > 0.45 + 0.4 * p.impulse + 0.3 * g.morale))
                continue;
            Fighter x;
            x.civilian = m, x.side = n == f.b;
            x.nerve = clamp01(0.3 + 0.3 * p.impulse + 0.3 * p.anger + 0.2 * g.morale - 0.15 * p.conscience + r.normal(0, 0.08));
            const double kind = r.uniform();
            const bool armed = come < g.arms;
            x.distant = armed && kind < 0.55;
            x.armed = armed || kind < 0.35;
            c.fighters.push_back(x);
            ++come;
        }
    }
    const auto of = [&](int side) {
        return std::count_if(c.fighters.begin(), c.fighters.end(), [&](const Fighter& x) { return x.side == side; });
    };
    if (of(0) < 2 || of(1) < 2) return;
    // A street near where one of the two is at home.
    const CrimeNetwork& g = at(w.regional.networks, host);
    const Building& home = at(w.buildings, at(w.civilians, at(g.members, r.index(sizeOf(g.members)))).home);
    const Id edge = streetInFront(home);
    if (edge == kNone) return;
    const Edge& e = at(w.edges, edge);
    const double middle =
        std::clamp(roadFoot(w, e, home.x, home.y).along, std::min(12.0, e.length / 2), std::max(e.length / 2, e.length - 12));
    c.edge = edge, c.district = home.district;
    const RoadSpot mid = streetSpot(edge, middle, 1.2, true);
    c.x = mid.x, c.y = mid.y;
    std::array<int, 2> n{};
    for (auto& x : c.fighters) {
        const int k = n[static_cast<size_t>(x.side)]++;
        const RoadSpot p =
            streetSpot(edge, std::clamp(middle + (x.side ? 1 : -1) * (kApart / 2 + 1.1 * (k / 2)), 1.0, e.length - 1),
                       1.0 + 1.1 * (k % 2), true);
        x.x = p.x, x.y = p.y;
        setOut(x.civilian, {PlaceKind::Point, e.from, p.x, p.y, p.heading}, Errand::Fight, c.id);
    }
    f.clash = c.id;
    s.clashes.push_back(std::move(c));
    ++s.stats.clashes;
    schedule(w.now + 10, EventType::ClashStep, sizeOf(s.clashes) - 1);
}

Clash* Simulation::clashAt(Id incident) {
    if (incident != kNone)
        for (auto c = w.society.clashes.rbegin(); c != w.society.clashes.rend(); ++c)
            if (c->incident == incident) return &*c;
    return nullptr;
}

/// Where a fighter stands in the clash at present.
bool Simulation::fights(const Fighter& f) const {
    const Civilian& c = at(w.civilians, f.civilian);
    return !f.gone && !f.down && atLarge(c) && c.mover == kNone && c.body.at.kind == PlaceKind::Point && !inContact(f.civilian);
}

void Simulation::clashMoment(const Clash& c, MomentKind kind, Id who, Id target, bool effect, const std::string& tool) {
    handles(clashKey(c.id), kind, 4 * int64_t{who} + 1, 4 * int64_t{target == kNone ? who : target} + 1, tool);
    w.society.moments.back().effect = effect;
}

/// People who live or walk there see it. Some call the police when the two groups stand there, more when it can be heard.
void Simulation::clashHeard(Clash& c, bool loud) {
    Society& s = w.society;
    if (c.loud || (c.offence != kNone && !loud && at(s.offences, c.offence).incident != kNone)) return;
    if (c.offence == kNone) {
        Id by = kNone;
        for (const auto& x : c.fighters)
            if (by == kNone || x.distant) by = x.civilian;
        Offence o;
        o.id = sizeOf(s.offences);
        o.kind = OffenceKind::Disorder;
        o.stage = OffenceStage::Done;
        o.offender = by, o.network = soul(by).network;
        o.severity = 0.6;
        o.district = c.district;
        o.place = {PlaceKind::Point, at(w.edges, c.edge).from, c.x, c.y, 0};
        o.t = w.now;
        sightings(o);
        c.offence = o.id;
        s.offences.push_back(std::move(o));
        ++s.stats.committed;
    }
    c.loud |= loud;
    Offence& o = at(s.offences, c.offence);
    if (loud) o.severity = 0.9;
    double soonest = loud ? 75 : 1e18; // it can be heard streets away
    for (auto& k : o.witnesses) {
        const double will = s.plots.uniform(), delay = s.plots.range(10, 70);
        if (k.heard || will > (loud ? 0.9 : 0.7) * (0.45 + 0.6 * at(w.civilians, k.civilian).trust)) continue;
        k.heard = true, soonest = std::min(soonest, delay);
    }
    if (o.incident == kNone && soonest < 1e17)
        schedule(w.now + static_cast<SimTime>(soonest), EventType::OffenceKnown, c.offence);
}

/// What one of them does to another.
void Simulation::clashHurts(Id clash, int victim, Id by, double harm) {
    Society& s = w.society;
    const Id person = at(at(s.clashes, clash).fighters, victim).civilian;
    {
        Clash& c = at(s.clashes, clash);
        Fighter& x = at(c.fighters, victim);
        x.wound += harm;
        x.nerve = clamp01(x.nerve - 0.5 * harm);
        Civilian& p = at(w.civilians, person);
        p.body.health = std::max(0.1, p.body.health - harm);
        ++p.injuries;
        recallPerson(person, RecallKind::Victim, by, 0.8);
        Offence o; // each of them answers for what they did
        o.id = sizeOf(s.offences);
        o.kind = OffenceKind::Assault, o.stage = OffenceStage::Done;
        o.offender = by, o.victim = person, o.network = soul(by).network;
        o.severity = clamp01(0.4 + harm), o.district = c.district;
        o.place = outdoors(p.body), o.t = w.now, o.incident = c.incident;
        s.offences.push_back(o);
        ++s.stats.committed, ++soul(by).offences;
        if (x.wound < kDown) return clashMoment(c, MomentKind::Wounded, person, by, true);
        x.down = true;
        clashMoment(c, MomentKind::Fall, person, by, true);
        ++(x.side ? c.hurtB : c.hurtA);
        for (auto& m : c.fighters)
            if (m.side == x.side) m.nerve = clamp01(m.nerve - 0.1);
    }
    const double total = std::min(1.0, at(at(s.clashes, clash).fighters, victim).wound);
    holster(4 * int64_t{person} + 1, clashKey(clash), 4 * int64_t{by} + 1);
    newPatient(person, total, at(s.clashes, clash).incident);
}

/// A side that has had enough for the moment goes back together, waits until everybody has their breath and nerve again, and
/// decides then. How often it does so is a matter of the profile; how strong it feels, of who is left.
bool Simulation::fallsBack(Clash& c, int side, SimTime endurance) {
    const auto me = static_cast<size_t>(side);
    if (c.regroup[me] > w.now) return true;
    if (c.stage != ClashStage::Open || c.rallies[me] >= w.scenario.tuning.frequency().rallies || c.police ||
        w.now - c.since > endurance)
        return false;
    double nerve = 0;
    int left = 0, others = 0;
    for (const auto& f : c.fighters)
        if (fights(f)) f.side == side ? (nerve += f.nerve, ++left) : ++others;
    if (left < 2 || !others || (nerve / left > 0.5 && left + 1 >= others)) return false;
    ++c.rallies[me], ++w.society.stats.rallies;
    c.regroup[me] = w.now + w.society.plots.between(35, 80);
    for (auto& f : c.fighters) {
        if (f.side != side || !fights(f)) continue;
        const Point2 p = rallyPoint(c, f);
        f.cover = f.fired = false, f.x = p.x, f.y = p.y;
        clashMoment(c, MomentKind::Cover, f.civilian, kNone, false);
    }
    return true;
}

/// What the leader of one side wants now. It follows from who they are, what lies between the groups, how the two sides compare
/// and what it has cost so far. Without the leader the others are more careful.
ClashAim Simulation::clashAim(const Clash& c, int side) const {
    const Feud& feud = at(w.society.feuds, c.feud);
    const CrimeNetwork& g = at(w.regional.networks, side ? feud.b : feud.a);
    std::array<double, 2> strength{};
    int came = 0, left = 0;
    bool led = false;
    for (const auto& f : c.fighters) {
        came += f.side == side;
        if (!fights(f)) continue;
        strength[static_cast<size_t>(f.side)] += 0.5 + f.nerve + 0.5 * f.armed + 0.5 * f.distant - 0.5 * f.wound;
        if (f.side == side) ++left, led |= f.civilian == g.leader;
    }
    const auto me = static_cast<size_t>(side);
    const double balance = (strength[me] - strength[1 - me]) / std::max(0.1, strength[0] + strength[1]);
    const double loss = came ? 1 - static_cast<double>(left) / came : 1;
    double drive = 0.25 * (g.morale - 0.5) - 0.5 * feud.relation + 0.9 * balance - 0.7 * loss - 0.35 * (c.police != 0);
    double calm = 0.4;
    if (led) {
        const Character& p = at(w.society.people, g.leader);
        drive += 0.4 * p.impulse + 0.3 * p.anger - 0.35 * p.conscience;
        calm = p.conscience;
    }
    if (c.stage == ClashStage::Open)
        return loss >= 0.6 || drive < -0.05 ? ClashAim::Leave : drive > 0.4 ? ClashAim::Press : ClashAim::Hold;
    if (drive < 0.05) return ClashAim::Leave;
    if (calm > 0.45 && drive < 0.55) return ClashAim::Talk;
    return drive > 0.55 ? ClashAim::Press : ClashAim::Hold;
}

/// Away from the others and, if there is such a place, out of their sight.
Point2 Simulation::rallyPoint(const Clash& c, const Fighter& f) const {
    double ox = 0, oy = 0, n = 0;
    for (const auto& x : c.fighters)
        if (x.side != f.side && fights(x)) {
            const Place& p = at(w.civilians, x.civilian).body.at;
            ox += p.x, oy += p.y, ++n;
        }
    const Place& me = at(w.civilians, f.civilian).body.at;
    if (n < 1) return {me.x, me.y};
    ox /= n, oy /= n;
    const double away = std::atan2(me.y - oy, me.x - ox);
    Point2 best{me.x, me.y};
    double most = -1;
    for (int k = 0; k < 27; ++k) {
        const double way = away + (k % 9 - 4) * 0.3, reach = 12 + 8 * (k / 9);
        const Point2 q{me.x + reach * std::cos(way), me.y + reach * std::sin(way)};
        if (!inSight(me.x, me.y, q.x, q.y)) continue;
        const double worth = std::hypot(q.x - ox, q.y - oy) + (inSight(ox, oy, q.x, q.y) ? 0 : 15);
        if (worth > most) most = worth, best = q;
    }
    return best;
}

/// The one of the other side who is nearest and in sight.
int Simulation::opponent(const Clash& c, const Fighter& me, double& away) const {
    int found = -1;
    const Place& a = at(w.civilians, me.civilian).body.at;
    away = 60;
    for (int i = 0; i < sizeOf(c.fighters); ++i) {
        const Fighter& x = at(c.fighters, i);
        if (x.side == me.side || !fights(x)) continue;
        const Place& b = at(w.civilians, x.civilian).body.at;
        if (const double d = std::hypot(a.x - b.x, a.y - b.y); d < away && inSight(a.x, a.y, b.x, b.y)) away = d, found = i;
    }
    return found;
}

/// Crews that have come take on one person each. How many of them it takes is their own judgement.
void Simulation::clashPoliced(Id clash) {
    Society& s = w.society;
    const Id incident = at(s.clashes, clash).incident;
    if (incident == kNone) return;
    std::vector<Id> crews;
    int there = 0;
    for (Id u : at(w.incidents, incident).units) {
        const Unit& x = at(w.units, u);
        if (x.status != UnitStatus::OnScene || x.crew.empty() || !at(w.agencies, x.agency).can[idx(Capability::Patrol)] ||
            provides(at(w.vehicles, x.vehicle).kind, Capability::Medical) || standsBack(x))
            continue;
        there += sizeOf(x.crew);
        if (!engaged(u)) crews.push_back(u);
    }
    if (crews.empty()) return;
    Clash& c = at(s.clashes, clash);
    if (!c.police) c.police = w.now;
    int left = 0;
    for (const auto& x : c.fighters) left += fights(x);
    const double nerve = observerOf(at(w.units, crews[0]).crew[0]).judgement;
    if (there < left &&
        w.now - c.police < static_cast<SimTime>(40 + 160 * nerve)) { // they wait for others, with their vehicle between
        Id armed = kNone;
        for (const auto& f : c.fighters)
            if (armed == kNone && f.shown && fights(f)) armed = f.civilian;
        est::Establishment e(*this);
        for (Id u : crews) {
            double x, y, h;
            vehiclePosition(at(w.vehicles, at(w.units, u).vehicle), x, y, h);
            const double far = std::max(0.1, std::hypot(x - c.x, y - c.y));
            for (size_t n = 0; n < at(w.units, u).crew.size(); ++n) {
                const Id p = at(w.units, u).crew[n];
                const auto b = std::find_if(s.beats.begin(), s.beats.end(), [&](const Beat& a) { return a.person == p; });
                if (b == s.beats.end() || b->chore == Chore::Return) continue;
                const double side = (n % 2 ? 1 : -1) * 0.8, dx = (x - c.x) / far, dy = (y - c.y) / far;
                const Place goal{PlaceKind::Point, b->goal.id, x + 2.4 * dx - side * dy, y + 2.4 * dy + side * dx,
                                 std::atan2(-dy, -dx)};
                if (std::hypot(b->goal.x - goal.x, b->goal.y - goal.y) < 0.5) {
                    b->until = std::max(b->until, w.now + 5);
                    const int64_t me = 4 * int64_t{p} + 2;
                    if (armed == kNone)
                        holster(me, clashKey(clash), me);
                    else if (const Id item = e.meansOf(p, true); b->there && item != kNone && e.firearm(item))
                        readyToFire(firearm(me, item), clashKey(clash), 4 * int64_t{armed} + 1);
                    continue;
                }
                b->goal = goal, b->there = false, b->lasts = 20, b->chore = Chore::Radio;
            }
        }
        return;
    }
    for (Id u : crews) {
        double x, y, h, least = 140;
        vehiclePosition(at(w.vehicles, at(w.units, u).vehicle), x, y, h);
        int pick = -1;
        for (int i = 0; i < sizeOf(at(s.clashes, clash).fighters); ++i) {
            const Fighter& f = at(at(s.clashes, clash).fighters, i);
            const Place& p = at(w.civilians, f.civilian).body.at;
            if (!fights(f)) continue;
            if (const double d = std::hypot(p.x - x, p.y - y); d < least) least = d, pick = i;
        }
        if (pick < 0) return;
        const Fighter f = at(at(s.clashes, clash).fighters, pick);
        if (!f.shown)
            for (Id p : at(w.units, u).crew) holster(4 * int64_t{p} + 2, clashKey(clash), 4 * int64_t{f.civilian} + 1);
        const Id contact = startContact(u, f.civilian, Purpose::Arrest, incident, at(s.clashes, clash).offence);
        if (contact == kNone) continue;
        PoliceContact& k = at(s.contacts, contact);
        k.carries = f.armed ? Carries::Weapon : Carries::Nothing;
        k.distant = f.distant && f.armed, k.shown = f.armed && f.shown;
        k.stance = k.shown ? Stance::Holding : Stance::Uneasy;
        k.nerve = f.nerve, k.wound = f.wound;
        k.tries = std::max(k.tries, 3);
        ++s.stats.clashContacts;
    }
}

void Simulation::clashStep(Id id) {
    Society& s = w.society;
    Rng& r = s.plots;
    if (at(s.clashes, id).stage == ClashStage::Over) return;
    {
        Clash& c = at(s.clashes, id);
        if (c.incident == kNone && c.offence != kNone) c.incident = at(s.offences, c.offence).incident;
        for (auto& f : c.fighters) { // those with whom somebody else has to do now
            const Civilian& p = at(w.civilians, f.civilian);
            if (f.gone || f.down) continue;
            if (!atLarge(p))
                f.gone = true;
            else if (c.stage > ClashStage::Gathering && soul(f.civilian).task != id && !inContact(f.civilian))
                f.gone = true;
        }
    }
    clashPoliced(id);
    Clash* c = &at(s.clashes, id);
    std::array<int, 2> here{}, coming{}, able{};
    for (const auto& f : c->fighters) {
        if (f.gone || f.down) continue;
        const auto side = static_cast<size_t>(f.side);
        ++able[side];
        ++(fights(f) ? here : coming)[side];
    }
    const auto turn = [&](ClashStage stage) { c->stage = stage, c->since = w.now; };
    if (c->stage == ClashStage::Gathering) {
        if (w.now < c->called) return schedule(c->called, EventType::ClashStep, id); // only in Operations Mode
        const bool all = !coming[0] && !coming[1];
        if (here[0] >= 1 && here[1] >= 1 && (all || w.now - c->called > 20 * kMinute || here[0] + here[1] >= 6)) {
            turn(ClashStage::Facing);
            Id a = kNone, b = kNone;
            for (const auto& f : c->fighters)
                if (fights(f)) (f.side ? b : a) = f.civilian;
            clashMoment(*c, MomentKind::Meet, a, b, false);
        } else if (w.now - c->called > kWaiting || !able[0] || !able[1]) {
            return clashOver(id, "the others did not come");
        }
        return schedule(w.now + (c->stage == ClashStage::Facing ? 1 : 10), EventType::ClashStep, id);
    }
    if (!here[0] || !here[1]) {
        if (!able[0] || !able[1] || w.now - c->since > 40)
            return clashOver(id,
                             here[0] == here[1] ? "ended by the police"
                             : c->aim[0] == static_cast<int>(ClashAim::Leave) || c->aim[1] == static_cast<int>(ClashAim::Leave)
                                 ? "one side withdraws"
                                 : "one side is gone");
    }
    const ProfileDef& often = w.scenario.tuning.frequency();
    const auto longest = static_cast<SimTime>(static_cast<double>(kLongest) * often.endurance);
    if (w.now - c->since > longest) return clashOver(id, "both sides leave");
    Feud& feud = at(s.feuds, c->feud);
    if (often.feuds > 0 && here[0] && here[1] && (w.now - c->since) % 6 == 0)
        for (int side = 0; side < 2; ++side) {
            const ClashAim now = clashAim(*c, side);
            if (now != ClashAim::Leave || w.now - c->since >= 18) at(c->aim, side) = static_cast<int>(now); // not at first sight
        }
    const auto wants = [&](int side, ClashAim aim) { return at(at(s.clashes, id).aim, side) == static_cast<int>(aim); };
    if (c->stage == ClashStage::Facing) {
        // Words first. Some leaders have come to talk, and some talk others out of it.
        double calm = 0;
        for (const auto& f : c->fighters)
            if (fights(f)) calm += (1 - f.nerve) / (here[0] + here[1]);
        const double words = r.uniform();
        if (w.now - c->since > 45 &&
            words < 0.012 * calm * (1.2 + feud.relation) * (1 + 2 * wants(0, ClashAim::Talk) + 2 * wants(1, ClashAim::Talk)))
            return clashOver(id, "they part after words");
        if (const SimTime t = w.now - c->since; t == 12 || t == 45 || t == 90) clashHeard(*c, false);
    }
    std::array<bool, 2> back{};
    if (often.rallies > 0)
        for (int side = 0; side < 2; ++side) back[static_cast<size_t>(side)] = fallsBack(*c, side, longest);
    int officers = 0;
    for (const auto& p : w.people)
        officers +=
            p.unit != kNone && p.body.at.kind == PlaceKind::Point && std::hypot(p.body.at.x - c->x, p.body.at.y - c->y) < 45;
    for (int i = 0; i < sizeOf(c->fighters); ++i) {
        c = &at(s.clashes, id);
        Fighter& f = at(c->fighters, i);
        if (!fights(f)) continue;
        const auto side = static_cast<size_t>(f.side);
        const Character& p = soul(f.civilian);
        Place& me = at(w.civilians, f.civilian).body.at;
        const double share = here[side] / std::max(1.0, static_cast<double>(here[0] + here[1])) - 0.5;
        const double drift = r.normal(0, 0.016), u = r.uniform(), luck = r.uniform(), harm = r.uniform();
        f.nerve = clamp01(
            f.nerve + 0.02 * share + 0.008 * p.impulse + 0.006 * p.anger - 0.0065 - 0.004 * std::min(officers, 6) + drift +
            (often.feuds > 0 && here[0] && here[1] && !wants(f.side, ClashAim::Leave) ? 0.0045 : 0)); // they stand together
        double away;
        const int other = opponent(*c, f, away);
        if (back[side]) { // out of the reach of the others they find their courage again
            f.nerve = clamp01(std::max(f.nerve, 0.27) + 0.007);
            if (std::hypot(me.x - f.x, me.y - f.y) > 0.6)
                stride(me, f.x, f.y, 3.2);
            else if (other >= 0) {
                const Place& a = at(w.civilians, at(c->fighters, other).civilian).body.at;
                me.heading = std::atan2(a.y - me.y, a.x - me.x);
            }
            if (c->regroup[side] <= w.now + 1) f.x = c->x, f.y = c->y; // and back again
            continue;
        }
        if (f.nerve < 0.26 || (wants(f.side, ClashAim::Leave) && u < 0.2)) { // enough
            f.gone = true;
            ++s.stats.clashFled;
            clashMoment(*c, MomentKind::Flee, f.civilian, kNone, false);
            holster(4 * int64_t{f.civilian} + 1, clashKey(id), 4 * int64_t{f.civilian} + 1);
            goHome(f.civilian);
            soul(f.civilian).errand = Errand::Flee;
            continue;
        }
        if (other < 0) {                                                                          // back to where the others are
            if (f.cover && u < 0.03 * f.nerve) f.cover = f.fired = false, f.x = c->x, f.y = c->y; // out again
            const Place goal{PlaceKind::Point, me.id, f.x, f.y, 0};
            walkTo(me, goal, 1.4);
            continue;
        }
        const Fighter& x = at(c->fighters, other);
        const Place them = at(w.civilians, x.civilian).body.at;
        me.heading = std::atan2(them.y - me.y, them.x - me.x);
        if (!f.shown && f.armed && u < 0.04 * f.nerve) {
            f.shown = true;
            clashMoment(*c, MomentKind::Show, f.civilian, x.civilian, false);
        }
        if (c->stage == ClashStage::Facing) {
            const double push = wants(f.side, ClashAim::Press) ? 2 : wants(f.side, ClashAim::Talk) ? 0.2 : 1;
            if (luck > push * 0.0005 * (1 + 8 * often.feuds) * std::max(0.0, f.nerve - 0.55) * (0.6 - feud.relation)) continue;
            turn(ClashStage::Open);
            ++s.stats.clashesOpen;
            clashHeard(*c, true);
        }
        if (c->stage == ClashStage::Open && f.fired && !f.cover &&
            f.nerve < 0.85) { // behind something, and wait for what the others do
            Point2 best{};
            double least = 25;
            for (const auto& v : w.vehicles) {
                if (v.mover != kNone || v.place.kind == PlaceKind::None || v.place.kind == PlaceKind::Vehicle) continue;
                if (v.place.kind == PlaceKind::Space && at(parking_->spaces, v.place.id).level != 0) continue;
                double a, b, h;
                vehiclePosition(v, a, b, h);
                if (std::hypot(a - me.x, b - me.y) > 25) continue;
                const double bx = a - them.x, by = b - them.y, far = std::max(0.1, std::hypot(bx, by));
                const Point2 q{a + 2.2 * bx / far, b + 2.2 * by / far};
                if (const double d = std::hypot(q.x - me.x, q.y - me.y); d < least && inSight(me.x, me.y, q.x, q.y))
                    least = d, best = q;
            }
            if (least >= 25) // no vehicle: round the corner of a house
                for (int n = 0; n < 36; ++n) {
                    const double reach = 6 + 6 * (n / 12), way = n % 12 * 0.5235987755982988;
                    const Point2 q{me.x + reach * std::cos(way), me.y + reach * std::sin(way)};
                    if (reach < least && inSight(me.x, me.y, q.x, q.y) && !inSight(them.x, them.y, q.x, q.y))
                        least = reach, best = q;
                }
            if (least < 25) {
                f.cover = true, f.x = best.x, f.y = best.y;
                clashMoment(*c, MomentKind::Cover, f.civilian, x.civilian, false);
            }
        }
        if (f.cover) {
            if (std::hypot(me.x - f.x, me.y - f.y) > 0.4) {
                stride(me, f.x, f.y, 3.4);
                continue;
            }
            if (u < 0.04 * f.nerve * (wants(f.side, ClashAim::Press) ? 2 : wants(f.side, ClashAim::Hold) ? 0.5 : 1))
                f.cover = f.fired = false; // out again
        }
        if (w.now < f.next) continue;
        const int64_t mine = 4 * int64_t{f.civilian} + 1, theirs = 4 * int64_t{x.civilian} + 1;
        if (f.distant) {
            Firearm& gun = firearm(mine, kNone);
            f.shown = true;
            if (gun.loaded + gun.spare <= 0) {
                f.distant = false, f.nerve = clamp01(f.nerve - 0.2);
                continue;
            }
            if (!readyToFire(gun, clashKey(id), theirs)) continue;
            f.next = w.now + 2 + static_cast<SimTime>(6 * u);
            const bool hit = luck < (x.cover ? 0.08 : 0.2) * (1 - away / 90) * (1 - 0.5 * f.wound);
            const Id by = f.civilian, target = x.civilian;
            const size_t shown = s.moments.size();
            clashMoment(*c, MomentKind::Attack, by, target, hit, "distant");
            Discharge& d = discharge(gun, clashKey(id), c->incident, theirs, hit, "sidearm");
            d.danger = true;
            if (!hit && shown < s.moments.size()) s.moments[shown].tx = d.tx, s.moments[shown].ty = d.ty;
            c = &at(s.clashes, id);
            for (auto& m : c->fighters)
                if (m.side != at(c->fighters, i).side) m.fired = true, m.nerve = clamp01(m.nerve - 0.02);
            clashHeard(*c, true);
            if (hit) clashHurts(id, other, by, 0.2 + 0.6 * harm);
            continue;
        }
        if (f.cover) continue;
        if (away > 1.5) {
            if (f.nerve > 0.4) walkTo(me, them, std::min(f.nerve > 0.6 ? 3.2 : 1.6, away - 1.1));
            continue;
        }
        f.next = w.now + 2 + static_cast<SimTime>(5 * u);
        const bool hit = luck < 0.3 * (1 - 0.5 * f.wound);
        const Id by = f.civilian;
        clashMoment(*c, MomentKind::Attack, by, x.civilian, hit, "near");
        if (hit) clashHurts(id, other, by, (f.armed ? 0.1 : 0.03) + (f.armed ? 0.35 : 0.13) * harm);
    }
    // Nobody stands where somebody else stands.
    c = &at(s.clashes, id);
    for (size_t i = 0; i < c->fighters.size(); ++i)
        for (size_t j = i + 1; j < c->fighters.size(); ++j) {
            if (!fights(c->fighters[i]) || !fights(c->fighters[j])) continue;
            Place &a = at(w.civilians, c->fighters[i].civilian).body.at, &b = at(w.civilians, c->fighters[j].civilian).body.at;
            const double d = std::hypot(a.x - b.x, a.y - b.y);
            if (d >= 0.85) continue;
            const double way = d > 0.05 ? std::atan2(b.y - a.y, b.x - a.x) : static_cast<double>(j), push = (0.9 - d) / 2;
            const Point2 p{a.x - push * std::cos(way), a.y - push * std::sin(way)},
                q{b.x + push * std::cos(way), b.y + push * std::sin(way)};
            if (inSight(a.x, a.y, p.x, p.y)) a.x = p.x, a.y = p.y;
            if (inSight(b.x, b.y, q.x, q.y)) b.x = q.x, b.y = q.y;
        }
    schedule(w.now + 1, EventType::ClashStep, id);
}

/// What it has done to the two groups, to the people who live there, and to how the groups stand to each other.
void Simulation::clashOver(Id id, const std::string& outcome) {
    Society& s = w.society;
    Rng& r = s.plots;
    Clash& c = at(s.clashes, id);
    Feud& f = at(s.feuds, c.feud);
    const bool met = c.stage > ClashStage::Gathering, fought = c.stage == ClashStage::Open;
    c.stage = ClashStage::Over, c.outcome = outcome, c.until = w.now;
    f.clash = kNone;
    if (c.incident != kNone)
        for (Id u : at(w.incidents, c.incident).units)
            if (!engaged(u))
                for (Id p : at(w.units, u).crew) holster(4 * int64_t{p} + 2, clashKey(id), 4 * int64_t{p} + 2);
    if (met) ++f.clashes, f.last = w.now;
    CrimeNetwork &a = at(w.regional.networks, f.a), &b = at(w.regional.networks, f.b);
    f.hurtA += c.hurtA, f.hurtB += c.hurtB;
    if (fought) {
        for (CrimeNetwork* n : {&a, &b}) n->fatigue = clamp01(n->fatigue + 0.25), ++n->clashes;
        a.hurt += c.hurtA, b.hurt += c.hurtB;
        a.morale = clamp01(a.morale + 0.08 * std::clamp(c.hurtB - c.hurtA, -2, 1));
        b.morale = clamp01(b.morale + 0.08 * std::clamp(c.hurtA - c.hurtB, -2, 1));
        // Some want it to end after such a night, others want to pay it back.
        const double after = r.uniform();
        f.relation = std::clamp(f.relation + (after < 0.45 ? 0.12 : -0.05 * (c.hurtA + c.hurtB)), -1.0, 1.0);
        for (const auto& p : w.civilians) { // it happened in front of their homes
            const Building& h = at(w.buildings, p.home);
            if (std::hypot(h.x - c.x, h.y - c.y) > 120) continue;
            soul(p.id).fear = clamp01(soul(p.id).fear + 0.25 * (1.3 - p.bravery));
            at(w.civilians, p.id).trust = clamp01(p.trust - 0.03);
        }
        District& d = at(w.districts, c.district);
        d.confidence = clamp01(d.confidence - 0.004 * (1 + c.hurtA + c.hurtB));
        s.cabinet = clamp01(s.cabinet - 0.002 * (1 + c.hurtA + c.hurtB));
        feudNote(f, "a fight in " + d.name + ", " + std::to_string(c.hurtA + c.hurtB) + " hurt: " + outcome);
    } else if (outcome == "they part after words") {
        f.relation = std::min(1.0, f.relation + r.range(0.08, 0.3));
        ++s.stats.clashesTalked;
        feudNote(f, "a meeting in " + at(w.districts, c.district).name + " that ended with words");
    }
    std::vector<Id> home;
    for (auto& x : c.fighters)
        if (!x.gone && !x.down) x.gone = true, home.push_back(x.civilian);
    for (Id p : home) {
        holster(4 * int64_t{p} + 1, clashKey(id), 4 * int64_t{p} + 1);
        if (inContact(p) || !atLarge(at(w.civilians, p))) continue;
        goHome(p);
        if (fought) soul(p).errand = Errand::Flee;
    }
}

/// The incident lasts as long as they are at it.
bool Simulation::clashHolds(Incident& inc) {
    const Clash* c = clashAt(inc.id);
    if (!c || c->stage == ClashStage::Over) return false;
    inc.work[0] = std::max(inc.work[0], 20.0);
    return true;
}

} // namespace metro
