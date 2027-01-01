// SPDX-License-Identifier: Apache-2.0
// What the sides, squads and people of a fight do in one second. See Engine.h. Commanders think every few seconds, people every
// two or three, and only movement and shots are worked out each second, so that a hundred of them stay cheap.
#include "Combat/Engine.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace metro::combat {

namespace {
constexpr double kPi = 3.14159265358979, kDownAt = 0.6, kApart = 0.85, kStopShort = 9, kIndoorStop = 7;
constexpr SimTime kCommandEvery = 6, kStalemate = 40, kPushLasts = 22, kTreats = 12, kSmokeLasts = 35, kStays = 14;
constexpr double kBreaks = 0.2, kReturns = 0.45;

double apart(const Spot& a, const Spot& b) {
    return std::hypot(a.x - b.x, a.y - b.y) + 6 * std::abs(a.floor - b.floor) + (a.building != b.building ? 4 : 0);
}
/// Certainly further than `reach`, along one axis alone: most of them are, and need no square root.
bool beyond(const Spot& a, const Spot& b, double reach) { return std::abs(a.x - b.x) > reach || std::abs(a.y - b.y) > reach; }
template <class T> auto& of(T& all, int i) { return all[static_cast<size_t>(i)]; }
const WeaponDef& def(WeaponKind k) { return kWeapons[idx(k)]; }

struct Scene {
    Battle& b;
    const std::vector<RoleDef>& roles;
    Environment& env;
    Rng& rng;
    SimTime now;
    std::vector<Event>& out;
    std::vector<Spot> places;    ///< used again and again
    std::vector<int> able, came; ///< of each side, at the beginning of this second

    const RoleDef& roleOf(const Combatant& f) const { return of(roles, f.role); }
    bool hostile(int a, int b2) const { return a != b2 && (of(b.sides, a).hostile >> b2 & 1); }
    void tell(EventKind kind, int who, int target = -1, bool hit = false, double harm = 0) {
        out.push_back({kind, who, target, hit, harm});
    }
    bool sees(const Spot& a, const Spot& c) const {
        for (const Smoke& s : b.smokes) {
            if (now < s.from || s.at.building != a.building || a.building != c.building) continue;
            const double dx = c.x - a.x, dy = c.y - a.y, l = std::max(1e-9, dx * dx + dy * dy);
            const double u = clamp01(((s.at.x - a.x) * dx + (s.at.y - a.y) * dy) / l);
            if (std::hypot(a.x + u * dx - s.at.x, a.y + u * dy - s.at.y) < kSmokeRadius) return false;
        }
        return env.sees(a, c);
    }
    /// The nearest one able to fight on a side that this one fights, in sight or not.
    int nearest(const Combatant& f, double reach = 1e9) const {
        int best = -1;
        for (int i = 0; i < static_cast<int>(b.fighters.size()); ++i) {
            const Combatant& x = of(b.fighters, i);
            if (beyond(f.at, x.at, reach)) continue;
            if (!x.able() || !hostile(f.side, x.side)) continue;
            if (const double d = apart(f.at, x.at); d < reach) reach = d, best = i;
        }
        return best;
    }
    /// The nearest that can be seen and reached with the weapon.
    int choose(const Combatant& f) {
        std::vector<std::pair<double, int>> all;
        const double reach = def(f.weapon).reach * 1.1;
        for (int i = 0; i < static_cast<int>(b.fighters.size()); ++i) {
            const Combatant& x = of(b.fighters, i);
            if (beyond(f.at, x.at, reach)) continue;
            if (!x.able() || !hostile(f.side, x.side)) continue;
            double d = apart(f.at, x.at);
            if (d > reach) continue;
            d *= x.activity == Activity::FallingBack ? 1.6 : x.sheltered ? 1.15 : 1; // whoever is a danger, first
            all.push_back({d, i});
        }
        const size_t few = std::min<size_t>(all.size(), 6);
        std::partial_sort(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(few), all.end());
        for (size_t n = 0; n < few; ++n)
            if (sees(f.at, of(b.fighters, all[n].second).at)) return all[n].second;
        return -1;
    }
    bool taken(const Spot& p, int but) const {
        for (int i = 0; i < static_cast<int>(b.fighters.size()); ++i) {
            const Combatant& x = of(b.fighters, i);
            if (beyond(x.goal, p, 1.1) || i == but || x.activity == Activity::Gone) continue;
            if (std::hypot(x.goal.x - p.x, x.goal.y - p.y) < 1.1 && x.goal.floor == p.floor && x.goal.building == p.building)
                return true;
        }
        return false;
    }
    /// A place that hides from `threat`, no further than `reach` from `from`.
    bool shelterNear(int me, const Spot& from, const Spot& threat, double reach, Spot& found) {
        places.clear();
        env.shelters(from, threat, reach, places);
        for (size_t n = 0; n < places.size() && n < 14; ++n)
            if (!taken(places[n], me) && env.free(places[n])) return found = places[n], true;
        return false;
    }
    double strength(int side, bool all) const {
        double sum = 0;
        for (const Combatant& f : b.fighters)
            if (f.able() && (all ? hostile(side, f.side) : f.side == side)) sum += (0.4 + f.nerve) * (1 - 0.5 * f.wound);
        return sum;
    }

    // --- Command ---------------------------------------------------------------------------------------------------------------
    void give(int squad, Order order) {
        Squad& q = of(b.squads, squad);
        if (q.order == order) return;
        q.order = order, q.ordered = now;
        for (Combatant& f : b.fighters)
            if (f.squad == squad && f.able()) f.think = std::min(f.think, now + rng.index(3));
        tell(EventKind::Order, squad);
    }
    void command(int side) {
        Side& s = of(b.sides, side);
        if (now < s.thinks) return;
        s.thinks = now + kCommandEvery;
        int joined = 0, fit = 0;
        std::vector<int> squads;
        for (int q = 0; q < static_cast<int>(b.squads.size()); ++q) {
            if (of(b.squads, q).side != side) continue;
            joined += of(b.squads, q).came;
            const int left = ableIn(b, q);
            fit += left;
            if (left) squads.push_back(q);
            int& leader = of(b.squads, q).leader;
            if (left && (leader < 0 || !of(b.fighters, leader).able()))
                for (int i = 0; i < static_cast<int>(b.fighters.size()); ++i)
                    if (of(b.fighters, i).squad == q && of(b.fighters, i).able()) {
                        leader = i; // the next one takes over
                        break;
                    }
        }
        if (squads.empty()) return;
        const double mine = strength(side, false), theirs = strength(side, true), share = mine / std::max(0.01, mine + theirs);
        const double loss = 1 - static_cast<double>(fit) / std::max(1, joined);
        const bool late = now - b.began > b.tuning.longest;
        const bool lost = loss > 0.35 + 0.5 * s.resolve || (loss > 0.25 && share < 0.42 - 0.22 * s.resolve);
        if (s.will == Will::Withdraw || (s.will == Will::Free && (lost || (late && share < 0.5))) || (late && loss > 0.5)) {
            for (int q : squads) give(q, Order::Withdraw);
            return;
        }
        if (b.first && now - b.changed > kStalemate / (0.6 + b.tuning.aggression) && share > 0.35 &&
            (s.objective == Objective::Take || share > 0.55) && s.will != Will::Hold) { // nothing moves any more: somebody has to
            ++s.pushes, b.changed = now;
            tell(EventKind::Push, of(b.squads, squads[0]).leader);
        }
        int turn = static_cast<int>(now / 24) + side, n = 0;
        for (int q : squads) {
            Squad& k = of(b.squads, q);
            if (k.reserve) {
                if (s.will == Will::Press || (s.will == Will::Free && b.first && (loss > 0.15 || now - b.first > 75)))
                    k.reserve = false;
                else {
                    give(q, Order::Reserve);
                    continue;
                }
            }
            const bool goes = s.objective == Objective::Take || s.will == Will::Press;
            Order order = Order::Hold;
            if (s.will == Will::Hold)
                order = Order::Hold;
            else if (goes)
                order = squads.size() == 1 || (turn + n) % 2 == 0 || now - b.changed < kPushLasts
                            ? (n % 3 == 1 ? Order::Flank : Order::Advance)
                            : Order::Support;
            else if (share > 0.58 && n == 0 && b.tuning.aggression > 0.3 && now - b.changed < kPushLasts && s.pushes)
                order = Order::Advance;
            give(q, order);
            ++n;
        }
    }

    // --- Everybody for themselves ---------------------------------------------------------------------------------------------
    void hurt(int who, int by, double harm) {
        Combatant& f = of(b.fighters, who);
        const double left = harm * (1 - f.armour);
        f.armour *= 0.97; // it does not get better by being hit
        f.wound = std::min(1.5, f.wound + left);
        f.nerve = clamp01(f.nerve - 0.35 * left / b.tuning.endurance);
        f.pressure = std::min(1.2, f.pressure + 0.5);
        if (f.wound < kDownAt) return tell(EventKind::Wounded, who, by, true, left);
        f.activity = Activity::Down, f.posture = Posture::Lying, f.since = now, f.target = f.patient = -1;
        f.goal = f.at, b.changed = now;
        if (by >= 0) ++of(b.fighters, by).downed;
        tell(EventKind::Fell, who, by, true, f.wound);
        for (Combatant& x : b.fighters)
            if (x.able() && x.side == f.side && !beyond(x.at, f.at, 40) && apart(x.at, f.at) < 40)
                x.nerve = clamp01(x.nerve - (x.squad == f.squad ? 0.07 : 0.03) / b.tuning.endurance);
    }
    void shoot(int me, int target) {
        Combatant& f = of(b.fighters, me);
        const WeaponDef& gun = def(f.weapon);
        const double d = apart(f.at, of(b.fighters, target).at);
        f.activity = Activity::Firing;
        f.at.h = std::atan2(of(b.fighters, target).at.y - f.at.y, of(b.fighters, target).at.x - f.at.x);
        f.next = now + gun.pause + rng.index(3) + (f.pressure > 0.4 ? 1 : 0);
        if (!b.first) b.first = now, b.changed = now;
        b.last = now;
        for (int n = 0; n < gun.burst && f.loaded > 0; ++n) {
            Combatant& x = of(b.fighters, target);
            --f.loaded, ++f.shots;
            const bool walks = x.activity == Activity::Running || x.activity == Activity::FallingBack;
            const double chance = gun.hit * (0.5 + f.skill) * (1 - 0.75 * std::min(1.0, d / gun.reach)) *
                                  (1 - 0.8 * env.shelter(x.at, f.at) * (x.sheltered ? 1 : 0.5)) * (walks ? 0.6 : 1) *
                                  (1 - 0.5 * std::min(1.0, f.pressure)) * (1 - 0.4 * f.wound) * b.tuning.accuracy *
                                  (x.posture == Posture::Standing ? 1 : 0.8);
            const bool hit = rng.chance(std::min(0.8, chance));
            const double harm = gun.harm * rng.range(0.6, 1.3);
            tell(EventKind::Shot, me, target, hit, hit ? harm : 0);
            for (Combatant& y : b.fighters)
                if (!beyond(y.at, x.at, 3) && y.able() && y.side == x.side && apart(y.at, x.at) < 3) {
                    y.pressure = std::min(1.2, y.pressure + gun.pressure);
                    y.nerve = clamp01(y.nerve - 0.03 * gun.pressure / b.tuning.endurance);
                }
            if (!hit) continue;
            ++f.hits;
            hurt(target, me, harm);
            if (!of(b.fighters, target).able()) break;
        }
    }
    /// Where somebody goes next, which follows from the order of their squad.
    void decide(int me, int threat) {
        Combatant& f = of(b.fighters, me);
        const Squad& q = of(b.squads, f.squad);
        const Side& s = of(b.sides, f.side);
        f.goal = f.at;
        if (q.order == Order::Reserve) return void(f.goal = q.start);
        if (threat < 0) { // nobody left to fight
            if (s.objective == Objective::Take) f.goal = s.place;
            return;
        }
        const Spot foe = of(b.fighters, threat).at;
        const double d = apart(f.at, foe);
        const bool inside = f.at.building != kNone || foe.building != kNone;
        const bool goes = q.order == Order::Advance || q.order == Order::Flank;
        const int turn = static_cast<int>(now / 7) + me;
        const bool pushes = now - b.changed < kPushLasts && s.pushes > 0;
        if (goes && inside && (f.at.building == foe.building || rng.chance(0.9))) {
            if (d > kIndoorStop || !sees(f.at, foe)) {
                if (f.at.building != kNone && turn % 3 == 0 && !pushes) return; // not everybody through the same door at once
                f.goal = foe;
            }
            return;
        }
        if (goes && !inside && (turn % 2 == 0 || pushes || d > 0.8 * def(f.weapon).reach)) {
            // From one shelter to the next, a little closer each time.
            const double stop = std::max(kStopShort, (pushes ? 0.16 : 0.24) * def(f.weapon).reach);
            if (d > stop + 2) {
                double way = std::atan2(foe.y - f.at.y, foe.x - f.at.x);
                if (q.order == Order::Flank && d > 18) way += (f.squad % 2 ? 1 : -1) * 0.9;
                const double go = std::min(d - stop, rng.range(8, 16));
                Spot ahead = f.at;
                ahead.x += go * std::cos(way), ahead.y += go * std::sin(way);
                if (Spot p; shelterNear(me, ahead, foe, 9, p) && apart(p, foe) < d + 3)
                    f.goal = p;
                else if (env.free(ahead) && !taken(ahead, me))
                    f.goal = ahead;
                if (roleOf(f).smoke && f.smoke > 0 && d > 16 && sees(f.at, foe)) {
                    --f.smoke;
                    Smoke k;
                    k.at = f.at, k.from = now + 2, k.until = now + kSmokeLasts;
                    const double at = std::min(0.45 * d, 14.0);
                    k.at.x += at * std::cos(way), k.at.y += at * std::sin(way);
                    b.smokes.push_back(k);
                    tell(EventKind::Smoke, me, static_cast<int>(b.smokes.size()) - 1);
                }
                return;
            }
        }
        // Here they stay. Out of sight if there is such a place, and another one if this one is under fire.
        const bool hidden = env.shelter(f.at, foe) > 0.35;
        // Nobody stays at one place for long: whoever has shot from it is known to be there.
        if (f.shots > 0 && f.pressure < 0.6 && now - f.settled > kStays + 7 * (me % 3) - 8 * b.tuning.aggression) {
            const double way = std::atan2(foe.y - f.at.y, foe.x - f.at.x) + (rng.chance(0.5) ? 1.4 : -1.4);
            const double go = inside ? rng.range(2, 5) : rng.range(5, 11);
            for (const double side : {way, way + 3.14159265}) {
                Spot aside = f.at;
                aside.x += go * std::cos(side), aside.y += go * std::sin(side);
                if (Spot p; shelterNear(me, aside, foe, inside ? 4 : 7, p) && apart(p, f.at) > 2) return void(f.goal = p);
                if (!hidden && env.free(aside) && !taken(aside, me) && env.sees(f.at, aside)) return void(f.goal = aside);
            }
            f.settled = now; // there is no other place
        }
        if (hidden && (f.pressure < 0.7 || !rng.chance(0.35))) return;
        if (Spot p; shelterNear(me, f.at, foe, hidden ? 9 : 16, p)) f.goal = p;
    }
    void act(int me) {
        Combatant& f = of(b.fighters, me);
        if (!f.able()) return;
        const RoleDef& role = roleOf(f);
        const Squad& q = of(b.squads, f.squad);
        Side& s = of(b.sides, f.side);
        f.pressure *= 0.86;
        const int threat = nearest(f);
        const Spot foe = threat >= 0 ? of(b.fighters, threat).at : f.at;
        const double d = threat >= 0 ? apart(f.at, foe) : 1e9;
        f.sheltered = threat >= 0 && env.shelter(f.at, foe) > 0.35;
        const bool led =
            q.leader >= 0 && q.leader != me && of(b.fighters, q.leader).able() && apart(of(b.fighters, q.leader).at, f.at) < 25;
        f.nerve =
            clamp01(f.nerve - 0.012 * f.pressure / b.tuning.endurance + (f.pressure < 0.2 ? 0.0022 : 0) + (led ? 0.0012 : 0));
        if (now - b.began > b.tuning.longest && s.objective != Objective::Take) f.nerve = clamp01(f.nerve - 0.004);

        if (!f.drawn && f.weapon != WeaponKind::None && threat >= 0 && (d < 120 || b.first)) {
            f.drawn = true, f.next = std::max(f.next, now + 2);
            tell(EventKind::Draw, me, threat);
        }
        // Enough. Some give up when the others are close, the rest get away from it and may find their nerve again.
        const bool leaves = q.order == Order::Withdraw;
        int against = 0;
        for (int i = 0; i < static_cast<int>(b.sides.size()); ++i) against += hostile(f.side, i) ? of(able, i) : 0;
        // The last ones of a side, with many before them.
        const bool alone = 3 * of(able, f.side) <= of(came, f.side) && against >= 3 * of(able, f.side) && d < 45;
        if (alone) f.nerve = clamp01(f.nerve - 0.03 / b.tuning.endurance);
        if (f.activity != Activity::FallingBack && (f.nerve < kBreaks || leaves)) {
            const double trapped = alone                                                     ? 0.75
                                   : f.at.building != kNone && foe.building == f.at.building ? 0.6
                                   : d < 30                                                  ? 0.45
                                                                                             : 0.15;
            if (s.surrenders && (rng.chance(trapped * (1.1 - f.nerve)) || (leaves && f.wound > 0.35))) {
                f.activity = Activity::Surrendered, f.posture = me % 3 ? Posture::Kneeling : Posture::Standing;
                f.since = now, f.goal = f.at, f.target = -1, f.drawn = false, b.changed = now;
                return tell(EventKind::Surrender, me, threat);
            }
            f.activity = Activity::FallingBack, f.goal = q.start, f.since = now, f.target = f.patient = -1;
            tell(EventKind::FallBack, me, threat);
        }
        const double slow = (1 - 0.45 * std::min(1.0, f.wound)) * role.pace;
        if (f.activity == Activity::FallingBack) {
            f.posture = Posture::Standing;
            Spot before = f.at;
            const double left = env.move(f.key, f.at, f.goal, 4.2 * slow);
            f.walked += std::hypot(f.at.x - before.x, f.at.y - before.y);
            if (left > 3 && now - f.since < 90) return;
            if (leaves) {
                f.activity = Activity::Gone;
                return tell(EventKind::Left, me);
            }
            f.nerve = clamp01(f.nerve + 0.02 * b.tuning.endurance);
            if (f.nerve > kReturns) {
                f.activity = Activity::Waiting, f.think = now, f.since = now;
                return tell(EventKind::Rally, me);
            }
            if (now - f.since > 75) f.activity = Activity::Gone, tell(EventKind::Left, me);
            return;
        }
        // Those who can help the hurt do so before anything else.
        if (role.medic) {
            if (f.patient >= 0 && (of(b.fighters, f.patient).activity != Activity::Down || of(b.fighters, f.patient).stable))
                f.patient = -1;
            if (f.patient < 0 && now >= f.think) {
                double least = 70;
                for (int i = 0; i < static_cast<int>(b.fighters.size()); ++i) {
                    const Combatant& x = of(b.fighters, i);
                    if (x.activity != Activity::Down || x.stable || hostile(f.side, x.side)) continue;
                    if (std::any_of(b.fighters.begin(), b.fighters.end(), [&](const Combatant& y) { return y.patient == i; }))
                        continue; // somebody is with them
                    if (const double away = apart(f.at, x.at); away < least) least = away, f.patient = i;
                }
                if (f.patient >= 0) {
                    const Spot& p = of(b.fighters, f.patient).at;
                    f.goal = p;
                    f.goal.x += 0.9 * std::cos(p.h + 1.57), f.goal.y += 0.9 * std::sin(p.h + 1.57);
                    f.since = now, f.activity = Activity::Running;
                }
            }
            if (f.patient >= 0) {
                Combatant& x = of(b.fighters, f.patient);
                if (f.activity != Activity::Treating) {
                    Spot before = f.at;
                    const double left = env.move(f.key, f.at, f.goal, 3.6 * slow);
                    f.walked += std::hypot(f.at.x - before.x, f.at.y - before.y);
                    f.posture = Posture::Standing;
                    if (left < 0.7 || apart(f.at, x.at) < 1.3) {
                        f.activity = Activity::Treating, f.posture = Posture::Kneeling, f.since = now;
                        f.at.h = std::atan2(x.at.y - f.at.y, x.at.x - f.at.x);
                        tell(EventKind::Aid, me, f.patient);
                    } else if (now - f.since > 60) {
                        f.patient = -1, f.think = now + 20;
                    }
                    return;
                }
                if (now - f.since < kTreats) return;
                x.stable = true;
                tell(EventKind::Stabilised, me, f.patient);
                f.patient = -1, f.activity = Activity::Waiting;
            }
        }
        if (f.activity == Activity::Reloading && now < f.next) return;
        if (now >= f.think) {
            f.think = now + 2 + rng.index(2);
            f.target = f.drawn ? choose(f) : -1;
            if (apart(f.at, f.goal) < 0.7 || now - f.since > 9) decide(me, threat), f.since = now;
        }
        if (f.target >= 0 && !of(b.fighters, f.target).able()) f.target = -1, f.think = now + 1;
        if (f.pressure > 0.75 && f.sheltered) { // nobody puts their head out now
            f.activity = Activity::Pinned, f.posture = Posture::Crouched;
            return;
        }
        if (f.loaded <= 0 && f.weapon != WeaponKind::None) {
            if (f.spare > 0) {
                --f.spare, f.loaded = def(f.weapon).load, f.next = now + def(f.weapon).reload;
                f.activity = Activity::Reloading, f.posture = f.sheltered ? Posture::Crouched : Posture::Kneeling;
                return tell(EventKind::Reload, me);
            }
            if (f.weapon != WeaponKind::Sidearm) // the other one at the belt
                f.weapon = WeaponKind::Sidearm, f.loaded = def(f.weapon).load, f.spare = 1, f.next = now + 2;
            else
                f.nerve = clamp01(f.nerve - 0.02);
        }
        const double left = std::hypot(f.goal.x - f.at.x, f.goal.y - f.at.y) +
                            (f.goal.floor != f.at.floor || f.goal.building != f.at.building ? 5 : 0);
        if (left > 0.5) {
            const bool close = f.target >= 0 && d < 22, inside = f.at.building != kNone;
            const double metres = (role.shield ? 1.7 : close || inside ? 1.9 : 4.0) * slow;
            const Spot before = f.at;
            env.move(f.key, f.at, f.goal, std::min(metres, std::max(0.4, left)));
            const double gone = std::hypot(f.at.x - before.x, f.at.y - before.y);
            f.walked += gone, f.settled = now;
            f.activity = metres > 2.5 ? Activity::Running : Activity::Walking;
            f.posture = close && !inside ? Posture::Crouched : Posture::Standing;
            if (gone < 0.05) f.goal = f.at; // no way through
            if (close || inside) {          // looks where the danger is and not where the feet go
                if (threat >= 0 && f.target >= 0) f.at.h = std::atan2(foe.y - f.at.y, foe.x - f.at.x);
                if (f.target >= 0 && now >= f.next && f.loaded > 0 && sees(f.at, of(b.fighters, f.target).at)) {
                    shoot(me, f.target);
                    of(b.fighters, me).activity = Activity::Walking;
                }
            }
            return;
        }
        if (threat >= 0) f.at.h = std::atan2(foe.y - f.at.y, foe.x - f.at.x);
        if (f.target < 0 || !f.drawn) {
            f.activity = f.sheltered ? Activity::Sheltered : Activity::Waiting;
            f.posture = f.sheltered || (threat >= 0 && d < 90) ? Posture::Crouched : Posture::Standing;
            return;
        }
        f.activity = Activity::Aiming;
        f.posture = role.shield || f.at.building != kNone ? Posture::Standing : me % 3 ? Posture::Kneeling : Posture::Standing;
        if (f.sheltered) f.posture = me % 2 ? Posture::Crouched : Posture::Standing;
        if (now >= f.next && f.loaded > 0) {
            if (sees(f.at, of(b.fighters, f.target).at))
                shoot(me, f.target);
            else
                f.target = -1;
        }
    }
    /// Nobody stands where somebody else stands.
    void separate() {
        // Nearly every pair is far apart. The places lie side by side here, so that finding this out costs next to nothing.
        std::vector<std::pair<double, double>> stands;
        stands.reserve(b.fighters.size());
        for (const Combatant& f : b.fighters) stands.push_back({f.at.x, f.at.y});
        for (size_t i = 0; i < b.fighters.size(); ++i)
            for (size_t j = i + 1; j < b.fighters.size(); ++j) {
                if (std::abs(stands[i].first - stands[j].first) > kApart ||
                    std::abs(stands[i].second - stands[j].second) > kApart)
                    continue;
                Combatant &x = b.fighters[i], &y = b.fighters[j];
                if (x.activity == Activity::Gone || y.activity == Activity::Gone || x.at.building != y.at.building ||
                    x.at.floor != y.at.floor)
                    continue;
                const double d = std::hypot(x.at.x - y.at.x, x.at.y - y.at.y);
                if (d >= kApart || x.patient == static_cast<int>(j) || y.patient == static_cast<int>(i)) continue;
                const double way = d > 0.02 ? std::atan2(y.at.y - x.at.y, y.at.x - x.at.x) : static_cast<double>(i + j);
                const double push = (kApart - d) / 2 + 0.02;
                Spot p = x.at, r = y.at;
                p.x -= push * std::cos(way), p.y -= push * std::sin(way);
                r.x += push * std::cos(way), r.y += push * std::sin(way);
                if (x.able() && env.free(p) && env.sees(x.at, p)) x.at.x = p.x, x.at.y = p.y, stands[i] = {p.x, p.y};
                if (y.able() && env.free(r) && env.sees(y.at, r)) y.at.x = r.x, y.at.y = r.y, stands[j] = {r.x, r.y};
            }
    }
    void finish() {
        std::vector<int> stand(b.sides.size());
        for (const Combatant& f : b.fighters) stand[static_cast<size_t>(f.side)] += f.able();
        bool on = false;
        for (int x = 0; x < static_cast<int>(stand.size()); ++x)
            for (int y = 0; y < static_cast<int>(stand.size()); ++y) on |= of(stand, x) && of(stand, y) && hostile(x, y);
        for (int x = 0; x < static_cast<int>(stand.size()); ++x) // those who are still to come will find somebody
            for (int y = 0; y < static_cast<int>(stand.size()); ++y) on |= (b.awaited >> x & 1) && of(stand, y) && hostile(x, y);
        const bool endless = now - b.began > 2 * b.tuning.longest;
        if (on && !endless) return;
        b.ended = now;
        int most = 0, down = 0, gaveUp = 0, left = 0;
        for (int x = 0; x < static_cast<int>(stand.size()); ++x)
            if (of(stand, x) > most) most = of(stand, x), b.winner = x;
        if (on) b.winner = -1;
        for (const Combatant& f : b.fighters)
            if (f.side != b.winner)
                down += f.activity == Activity::Down, gaveUp += f.activity == Activity::Surrendered,
                    left += f.activity == Activity::Gone;
        b.outcome = on                     ? "both sides break off"
                    : b.winner < 0         ? "nobody is left standing"
                    : gaveUp > down + left ? "they give up"
                    : left > down + gaveUp ? "they get away"
                    : down > left + gaveUp ? "they are overcome"
                                           : "they are scattered";
        tell(EventKind::Over, -1);
    }
};
} // namespace

const std::vector<RoleDef>& commonRoles() {
    static const std::vector<RoleDef> all = {
        {"patrol", "Patrol", WeaponKind::Sidearm, 0.3, 1, 0.5, 0.45, false, false, false, 0, 3, false},
        {"assault", "Assault", WeaponKind::Carbine, 0.6, 0.95, 0.75, 0.65, false, false, false, 0, 4, false},
        {"leader", "Team leader", WeaponKind::Carbine, 0.6, 0.95, 0.85, 0.65, false, false, true, 1, 4, false},
        {"shield", "Shield bearer", WeaponKind::Sidearm, 0.8, 0.8, 0.85, 0.5, false, true, false, 0, 4, false},
        {"marksman", "Marksman", WeaponKind::Rifle, 0.45, 0.85, 0.7, 0.8, false, false, false, 0, 4, false},
        {"medic", "Medic", WeaponKind::Sidearm, 0.5, 1, 0.75, 0.4, true, false, false, 1, 2, false},
        {"technician", "Technician", WeaponKind::Sidearm, 0.45, 0.95, 0.6, 0.45, false, false, false, 1, 2, true},
        {"breacher", "Breacher", WeaponKind::Shotgun, 0.6, 0.95, 0.75, 0.55, false, false, false, 1, 4, false},
        {"fighter", "Fighter", WeaponKind::Sidearm, 0.05, 1, 0.45, 0.4, false, false, false, 0, 4, false},
        {"gunner", "Gunner", WeaponKind::Automatic, 0.2, 0.9, 0.6, 0.4, false, false, false, 0, 4, false},
        {"raider", "Raider", WeaponKind::Carbine, 0.2, 1, 0.55, 0.45, false, false, false, 0, 4, false},
        {"ringleader", "Ringleader", WeaponKind::Carbine, 0.3, 1, 0.75, 0.5, false, false, true, 1, 4, false},
    };
    return all;
}
int roleNamed(const std::vector<RoleDef>& roles, const std::string& key) {
    for (size_t i = 0; i < roles.size(); ++i)
        if (roles[i].key == key) return static_cast<int>(i);
    return 0;
}

int ableOf(const Battle& b, int side) {
    return static_cast<int>(
        std::count_if(b.fighters.begin(), b.fighters.end(), [&](const Combatant& f) { return f.side == side && f.able(); }));
}
int ableIn(const Battle& b, int squad) {
    return static_cast<int>(
        std::count_if(b.fighters.begin(), b.fighters.end(), [&](const Combatant& f) { return f.squad == squad && f.able(); }));
}

int join(Battle& b, const std::vector<RoleDef>& roles, int64_t key, int squad, int role, const Spot& at, double nerve,
         double skill) {
    const RoleDef& r = of(roles, role);
    Combatant f;
    f.key = key, f.squad = squad, f.side = of(b.squads, squad).side, f.role = role, f.weapon = r.weapon;
    f.at = f.goal = at;
    f.nerve = clamp01(0.5 * nerve + 0.5 * r.steady + 0.1), f.skill = clamp01(0.5 * skill + 0.5 * r.aim), f.armour = r.armour;
    f.loaded = def(f.weapon).load, f.spare = r.spare, f.smoke = r.smoke;
    b.fighters.push_back(f);
    const int i = static_cast<int>(b.fighters.size()) - 1;
    Squad& q = of(b.squads, squad);
    ++q.came;
    if (q.leader < 0 || r.leads) q.leader = i;
    return i;
}

void step(Battle& b, const std::vector<RoleDef>& roles, Environment& env, Rng& rng, SimTime now, std::vector<Event>& out) {
    if (b.over() || b.fighters.empty()) return;
    if (!b.began) b.began = b.changed = now;
    b.smokes.erase(std::remove_if(b.smokes.begin(), b.smokes.end(), [&](const Smoke& s) { return s.until <= now; }),
                   b.smokes.end());
    Scene s{b, roles, env, rng, now, out, {}, std::vector<int>(b.sides.size()), std::vector<int>(b.sides.size())};
    for (const Combatant& f : b.fighters) ++of(s.came, f.side), of(s.able, f.side) += f.able();
    for (int i = 0; i < static_cast<int>(b.sides.size()); ++i) s.command(i);
    const int all = static_cast<int>(b.fighters.size());
    const int from = static_cast<int>(now % all); // nobody is always the first to shoot
    for (int i = 0; i < all; ++i) s.act((from + i) % all);
    s.separate();
    s.finish();
}

// --- A field with boxes -------------------------------------------------------------------------------------------------------

namespace {
bool cuts(const Box& k, const Spot& a, const Spot& b) {
    double from = 0, to = 1;
    const auto cut = [&](double p, double q, double half) {
        const double d = q - p;
        if (std::abs(d) < 1e-9) return std::abs(p) < half;
        const double u = (-half - p) / d, v = (half - p) / d;
        from = std::max(from, std::min(u, v)), to = std::min(to, std::max(u, v));
        return from < to;
    };
    return cut(a.x - k.x, b.x - k.x, k.w / 2) && cut(a.y - k.y, b.y - k.y, k.d / 2);
}
bool within(const Box& k, const Spot& p, double more) {
    return std::abs(p.x - k.x) < k.w / 2 + more && std::abs(p.y - k.y) < k.d / 2 + more;
}
} // namespace

bool Field::sees(const Spot& a, const Spot& b) const {
    return std::none_of(boxes.begin(), boxes.end(), [&](const Box& k) { return k.high && cuts(k, a, b); });
}
bool Field::free(const Spot& p) const {
    return std::abs(p.x) < half && std::abs(p.y) < half &&
           std::none_of(boxes.begin(), boxes.end(), [&](const Box& k) { return within(k, p, 0.3); });
}
double Field::move(int64_t, Spot& me, const Spot& goal, double metres) {
    const double left = std::hypot(goal.x - me.x, goal.y - me.y);
    if (left < 1e-6) return 0;
    const double way = std::atan2(goal.y - me.y, goal.x - me.x), step = std::min(metres, left);
    for (const double turn : {0.0, 0.4, -0.4, 0.8, -0.8, 1.2, -1.2, 1.6, -1.6}) {
        Spot p = me;
        p.x += step * std::cos(way + turn), p.y += step * std::sin(way + turn), p.h = way + turn;
        if (!free(p) || std::any_of(boxes.begin(), boxes.end(), [&](const Box& k) { return cuts(k, me, p); })) continue;
        me = p;
        break;
    }
    return std::hypot(goal.x - me.x, goal.y - me.y);
}
double Field::shelter(const Spot& me, const Spot& from) const {
    double best = 0;
    for (const Box& k : boxes)
        if (within(k, me, 1.6) && cuts(k, me, from)) best = std::max(best, k.high ? 0.9 : 0.7);
    if (best > 0) return best;
    // At a corner: somebody a step aside would be hidden.
    for (const Box& k : boxes)
        if (k.high && within(k, me, 1.2)) {
            Spot in = me;
            in.x += k.x > me.x ? 0.9 : -0.9, in.y += k.y > me.y ? 0.9 : -0.9;
            if (cuts(k, in, from)) best = 0.6;
        }
    return best;
}
void Field::shelters(const Spot& me, const Spot& threat, double reach, std::vector<Spot>& out) const {
    for (const Box& k : boxes) {
        const double near = reach + std::max(k.w, k.d);
        if (std::abs(k.x - me.x) > near || std::abs(k.y - me.y) > near || std::hypot(k.x - me.x, k.y - me.y) > near) continue;
        for (const double u : {-1.0, 0.0, 1.0})
            for (const double v : {-1.0, 0.0, 1.0}) {
                if (u == 0 && v == 0) continue;
                Spot p = me;
                p.x = k.x + u * (k.w / 2 + 0.6), p.y = k.y + v * (k.d / 2 + 0.6);
                if (std::hypot(p.x - me.x, p.y - me.y) < reach && shelter(p, threat) > 0.35) out.push_back(p);
            }
    }
    std::sort(out.begin(), out.end(), [&](const Spot& a, const Spot& b) {
        const double p = std::hypot(a.x - me.x, a.y - me.y), q = std::hypot(b.x - me.x, b.y - me.y);
        return p != q ? p < q : a.x < b.x;
    });
}

} // namespace metro::combat
