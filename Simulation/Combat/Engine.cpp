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
constexpr double kMedicReach = 70, kAnybodyReach = 24, kDragPace = 1.2, kFarFromLeader = 26, kCell = 14;
constexpr SimTime kDresses = 7, kPatience = 7, kShuns = 30;
constexpr double kResolve = 0.15; ///< how much more another duty has to matter before somebody drops theirs

double apart(const Spot& a, const Spot& b) {
    return std::hypot(a.x - b.x, a.y - b.y) + 6 * std::abs(a.floor - b.floor) + (a.building != b.building ? 4 : 0);
}
/// Certainly further than `reach`: most of them are, and need no square root.
bool beyond(const Spot& a, const Spot& b, double reach) {
    const double dx = a.x - b.x, dy = a.y - b.y;
    return dx * dx + dy * dy > reach * reach * (1 + 1e-9);
}
template <class T> auto& of(T& all, int i) { return all[static_cast<size_t>(i)]; }
const WeaponDef& def(WeaponKind k) { return kWeapons[idx(k)]; }

/// Who is near a place, without asking everybody: a grid over where people stand. Whoever is outside of it counts to its edge,
/// which makes them nearer at most, never further. A small fight has a single cell.
class Near {
  public:
    explicit Near(const std::vector<Combatant>& all) : cell_(all.size()) {
        double x1 = -1e18, y1 = -1e18;
        x0_ = y0_ = 1e18;
        for (const Combatant& f : all)
            x0_ = std::min(x0_, f.at.x), y0_ = std::min(y0_, f.at.y), x1 = std::max(x1, f.at.x), y1 = std::max(y1, f.at.y);
        if (all.size() > 48)
            nx_ = std::clamp(1 + static_cast<int>((x1 - x0_) / kCell), 1, 64),
            ny_ = std::clamp(1 + static_cast<int>((y1 - y0_) / kCell), 1, 64);
        cells_.resize(static_cast<size_t>(nx_ * ny_));
        for (int i = 0; i < static_cast<int>(all.size()); ++i) of(cells_, of(cell_, i) = cellAt(of(all, i).at)).push_back(i);
    }
    void moved(int i, const Spot& to) {
        const int now = cellAt(to), before = of(cell_, i);
        if (now == before) return;
        auto& old = of(cells_, before);
        old.erase(std::find(old.begin(), old.end(), i));
        of(cells_, of(cell_, i) = now).push_back(i);
    }
    /// Everybody who may be within `reach`, in no particular order, and some who are not.
    template <class F> void around(const Spot& p, double reach, F&& f) const {
        const int ax = column(p.x - reach), bx = column(p.x + reach), ay = row(p.y - reach), by = row(p.y + reach);
        for (int y = ay; y <= by; ++y)
            for (int x = ax; x <= bx; ++x)
                for (const int i : of(cells_, y * nx_ + x)) f(i);
    }
    /// The same from near to far. `f` returns the distance beyond which nobody is of interest any more.
    template <class F> void outwards(const Spot& p, F&& f) const {
        const int cx = column(p.x), cy = row(p.y);
        double reach = 1e18;
        for (int ring = 0; ring <= std::max(nx_, ny_) && (ring - 1) * kCell <= reach; ++ring)
            for (int y = std::max(0, cy - ring); y <= std::min(ny_ - 1, cy + ring); ++y) {
                const bool whole = y == cy - ring || y == cy + ring;
                for (int x = cx - ring; x <= cx + ring; x += whole || !ring ? 1 : 2 * ring)
                    if (x >= 0 && x < nx_)
                        for (const int i : of(cells_, y * nx_ + x)) reach = f(i);
            }
    }

  private:
    int column(double x) const { return nx_ < 2 ? 0 : static_cast<int>(std::clamp((x - x0_) / kCell, 0.0, nx_ - 1.0)); }
    int row(double y) const { return ny_ < 2 ? 0 : static_cast<int>(std::clamp((y - y0_) / kCell, 0.0, ny_ - 1.0)); }
    int cellAt(const Spot& p) const { return row(p.y) * nx_ + column(p.x); }
    double x0_ = 0, y0_ = 0;
    int nx_ = 1, ny_ = 1;
    std::vector<std::vector<int>> cells_;
    std::vector<int> cell_;
};

struct Scene {
    Battle& b;
    const std::vector<RoleDef>& roles;
    Environment& env;
    Rng& rng;
    SimTime now;
    std::vector<Event>& out;
    std::vector<Spot> places;    ///< used again and again
    std::vector<int> able, came; ///< of each side, at the beginning of this second
    Near near;
    std::vector<int> helper = {}; ///< for each person who somebody is on the way to or busy with: who that is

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
        near.outwards(f.at, [&](int i) {
            const Combatant& x = of(b.fighters, i);
            if (beyond(f.at, x.at, reach) || !x.able() || !hostile(f.side, x.side)) return reach;
            if (const double d = apart(f.at, x.at); d < reach || (d == reach && i < best)) reach = d, best = i;
            return reach;
        });
        return best;
    }
    /// The nearest that can be seen and reached with the weapon.
    int choose(const Combatant& f) {
        std::vector<std::pair<double, int>> all;
        const double reach = def(f.weapon).reach * 1.1;
        near.around(f.at, reach, [&](int i) {
            const Combatant& x = of(b.fighters, i);
            if (beyond(f.at, x.at, reach) || !x.able() || !hostile(f.side, x.side)) return;
            double d = apart(f.at, x.at);
            if (d > reach) return;
            d *= x.activity == Activity::FallingBack ? 1.6 : x.sheltered ? 1.15 : 1; // whoever is a danger, first
            all.push_back({d, i});
        });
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
    bool shunned(const Combatant& f, const Spot& p) const {
        return now < f.shuns && std::hypot(f.shunX - p.x, f.shunY - p.y) < 2.5;
    }
    /// A place that hides from `threat`, no further than `reach` from `from`.
    bool shelterNear(int me, const Spot& from, const Spot& threat, double reach, Spot& found) {
        places.clear();
        env.shelters(from, threat, reach, places);
        for (size_t n = 0; n < places.size() && n < 14; ++n)
            if (!shunned(of(b.fighters, me), places[n]) && !taken(places[n], me) && env.free(places[n]))
                return found = places[n], true;
        return false;
    }
    double strength(int side, bool all) const {
        double sum = 0;
        for (const Combatant& f : b.fighters)
            if (f.able() && (all ? hostile(side, f.side) : f.side == side)) sum += (0.4 + f.nerve) * (1 - 0.5 * f.wound);
        return sum;
    }

    double worth(const Combatant& f) const { return f.nerve + 0.5 * roleOf(f).leads - 0.5 * f.wound; }
    /// Who leads somebody at the moment: their own leader, or the one of the squad that they have joined.
    int leaderOf(const Combatant& f) const {
        const Squad& q = of(b.squads, f.squad);
        const int i = q.with >= 0 ? of(b.squads, q.with).leader : q.leader;
        return i >= 0 && of(b.fighters, i).able() ? i : -1;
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
            if (left && (leader < 0 || !of(b.fighters, leader).able())) { // the steadiest of them takes over
                leader = -1;
                for (int i = 0; i < static_cast<int>(b.fighters.size()); ++i)
                    if (const Combatant& f = of(b.fighters, i);
                        f.squad == q && f.able() && (leader < 0 || worth(f) > worth(of(b.fighters, leader))))
                        leader = i;
            }
        }
        for (const int q : squads) { // what is left of a squad goes with the nearest whole one
            Squad& k = of(b.squads, q);
            if (k.with >= 0 && !ableIn(b, k.with)) k.with = -1;
            if (k.with >= 0 || k.reserve || ableIn(b, q) > std::min(2, k.came / 3)) continue;
            double least = 45;
            for (const int o : squads) {
                const Squad& x = of(b.squads, o);
                if (o == q || x.with >= 0 || x.reserve || ableIn(b, o) <= ableIn(b, q)) continue;
                if (const double d = apart(of(b.fighters, k.leader).at, of(b.fighters, x.leader).at); d < least)
                    least = d, k.with = o;
            }
            if (k.with >= 0) tell(EventKind::Join, q, k.with);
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
        for (const int q : squads)
            if (const int with = of(b.squads, q).with; with >= 0) give(q, of(b.squads, with).order);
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
        letGo(who);
        f.activity = Activity::Down, f.posture = Posture::Lying, f.since = now, f.target = -1, f.duty = Duty::Fight;
        f.goal = f.at, b.changed = now;
        if (by >= 0) ++of(b.fighters, by).downed;
        tell(EventKind::Fell, who, by, true, f.wound);
        near.around(f.at, 40, [&](int i) {
            if (Combatant& x = of(b.fighters, i); x.able() && x.side == f.side && apart(x.at, f.at) < 40)
                x.nerve = clamp01(x.nerve - (x.squad == f.squad ? 0.07 : 0.03) / b.tuning.endurance);
        });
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
            near.around(x.at, 3, [&](int i) {
                if (Combatant& y = of(b.fighters, i); y.able() && y.side == x.side && apart(y.at, x.at) < 3) {
                    y.pressure = std::min(1.2, y.pressure + gun.pressure);
                    y.nerve = clamp01(y.nerve - 0.03 * gun.pressure / b.tuning.endurance);
                }
            });
            if (!hit) continue;
            ++f.hits;
            hurt(target, me, harm);
            if (!of(b.fighters, target).able()) break;
        }
    }
    /// To a place where several go: everybody to a spot of their own round it. Whoever is there stays where they are.
    void gather(int me, const Spot& place, double near_) {
        Combatant& f = of(b.fighters, me);
        if (apart(f.at, place) < near_) return;
        for (int n = 0; n < 6; ++n) {
            const double way = 2.399963 * (me + n), far = 1.6 + 1.1 * ((me + n) % 5);
            Spot p = place;
            p.x += far * std::cos(way), p.y += far * std::sin(way);
            if (env.free(p) && env.sees(p, place) && !taken(p, me) && !shunned(f, p)) return void(f.goal = p);
        }
        if (!shunned(f, place)) f.goal = place;
    }
    /// Where somebody goes next, which follows from the order of their squad.
    void decide(int me, int threat) {
        Combatant& f = of(b.fighters, me);
        const Squad& q = of(b.squads, f.squad);
        const Side& s = of(b.sides, f.side);
        f.goal = f.at;
        if (q.order == Order::Reserve) return gather(me, q.start, 7);
        if (threat < 0) { // nobody left to fight
            if (s.objective == Objective::Take) gather(me, s.place, 9);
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
    /// Whether somebody else stands there or comes to stand there.
    bool crowded(int me, const Spot& p) const {
        bool any = false;
        near.around(p, 0.7, [&](int i) {
            const Combatant& x = of(b.fighters, i);
            any |= i != me && i != of(b.fighters, me).patient && x.able() && x.at.building == p.building &&
                   x.at.floor == p.floor && !beyond(x.at, p, 0.7);
        });
        return any;
    }
    /// A step towards the goal that does not end inside somebody: past them on one side, or a little behind.
    double go(int me, double metres) {
        Combatant& f = of(b.fighters, me);
        const Spot before = f.at;
        const double left = env.move(f.key, f.at, f.goal, metres);
        if (!crowded(me, f.at) || f.at.building != before.building || f.at.floor != before.floor) return left;
        const Spot straight = f.at;
        const double way = std::atan2(straight.y - before.y, straight.x - before.x), side = me % 2 ? 0.95 : -0.95;
        for (const double off : {side, -side}) {
            Spot p = straight;
            p.x -= off * std::sin(way), p.y += off * std::cos(way);
            if (!env.free(p) || !env.sees(before, p) || crowded(me, p)) continue;
            p.h = way, f.at = p;
            return std::max(0.0, left - 0.3);
        }
        f.at = before;
        const double behind = env.move(f.key, f.at, f.goal, 0.45 * metres);
        if (!crowded(me, f.at)) return behind;
        f.at = before;
        return left + metres; // there is no room now
    }
    void letGo(int me) {
        Combatant& f = of(b.fighters, me);
        if (f.patient >= 0 && of(helper, f.patient) == me) of(helper, f.patient) = -1;
        f.patient = -1;
    }
    /// The way back is barred: to another place away from the danger, where their own people gather if possible.
    void aside(int me, const Spot& foe) {
        Combatant& f = of(b.fighters, me);
        ++f.stalls;
        for (const Squad& q : b.squads)
            if (q.side == f.side && apart(q.start, f.goal) > 6 && apart(q.start, foe) > 25 && apart(q.start, f.at) < 80 &&
                f.stalls % 3 == 1)
                return void(f.goal = q.start);
        const double way = std::atan2(f.at.y - foe.y, f.at.x - foe.x);
        for (const double turn : {0.0, 0.7, -0.7, 1.4, -1.4}) {
            Spot p = f.at;
            p.x += 18 * std::cos(way + turn), p.y += 18 * std::sin(way + turn);
            if (env.free(p) && env.sees(f.at, p)) return void(f.goal = p);
        }
    }
    /// Somebody gets no nearer to where they are going. They give that place up for a while and think again.
    void stuck(Combatant& f) {
        f.shunX = f.goal.x, f.shunY = f.goal.y, f.shuns = now + kShuns;
        f.goal = f.at, f.way = {}, f.think = now, ++f.stalls;
        if (f.duty == Duty::Regroup) f.duty = Duty::Fight, f.chosen = now;
    }

    // --- What matters most ----------------------------------------------------------------------------------------------------
    /// How much somebody who is hurt matters to `me`; below zero they do not go. Whoever has learned it goes far and under fire;
    /// others help who lies close by, when there is a moment for it and nobody better is near.
    double aidMatters(int me, int who, double danger) const {
        const Combatant &f = of(b.fighters, me), &x = of(b.fighters, who);
        if (x.activity != Activity::Down || x.stable || hostile(f.side, x.side)) return -1;
        if (of(helper, who) >= 0 && of(helper, who) != me) return -1;
        const double away = apart(f.at, x.at);
        const bool medic = roleOf(f).medic;
        if (now < f.shuns && std::hypot(f.shunX - x.at.x, f.shunY - x.at.y) < 2.5) return -1;
        if (medic) return away > kMedicReach ? -1 : 1.3 - away / kMedicReach - 0.3 * f.pressure;
        if (away > kAnybodyReach || f.pressure > 0.5 || f.wound > 0.35) return -1;
        return (x.squad == f.squad ? 0.95 : 0.75) - away / kAnybodyReach * 0.5 - 0.8 * f.pressure - (danger < 12 ? 0.5 : 0);
    }
    /// Somebody of the same side who has learned to help, is free and would be there in time.
    bool medicNear(int who) const {
        const Combatant& x = of(b.fighters, who);
        bool found = false;
        near.around(x.at, 30, [&](int i) {
            const Combatant& y = of(b.fighters, i);
            found |= y.able() && y.side == x.side && roleOf(y).medic && y.patient < 0 && y.activity != Activity::FallingBack &&
                     apart(y.at, x.at) < 30;
        });
        return found;
    }
    /// Chooses what somebody does next. They keep to what they are doing unless something else matters clearly more.
    void weigh(int me, int threat, double d) {
        Combatant& f = of(b.fighters, me);
        const Squad& q = of(b.squads, f.squad);
        const bool medic = roleOf(f).medic, shoots = f.target >= 0 && d < 30;
        // To fight matters more the closer the others are, and nothing at all when nobody is there.
        double best = threat < 0 ? 0.05 : medic ? 0.1 : shoots ? 0.55 : 0.35;
        Duty duty = Duty::Fight;
        int who = -1;
        if (f.duty == Duty::Fight) best += kResolve;
        near.around(f.at, medic ? kMedicReach : kAnybodyReach, [&](int i) {
            double m = aidMatters(me, i, d) + (f.duty == Duty::Aid && f.patient == i ? kResolve : 0);
            if (m <= best && !(m == best && duty == Duty::Aid && i < who)) return;
            if (!medic && f.patient != i && medicNear(i)) return;
            best = m, duty = Duty::Aid, who = i;
        });
        if (medic && duty != Duty::Aid && f.pressure < 0.4) // nobody lies there: then those who are still on their feet
            near.around(f.at, 20, [&](int i) {
                const Combatant& x = of(b.fighters, i);
                if (i == me || !x.able() || x.side != f.side || x.dressed || x.wound < 0.2 || x.pressure > 0.4) return;
                if (x.activity == Activity::FallingBack || (of(helper, i) >= 0 && of(helper, i) != me)) return;
                const double m =
                    0.3 + 0.5 * x.wound - apart(f.at, x.at) / 40 + (f.duty == Duty::Dress && f.patient == i ? kResolve : 0);
                if (m > best || (m == best && duty == Duty::Dress && i < who)) best = m, duty = Duty::Dress, who = i;
            });
        if (const int leader = leaderOf(f); leader >= 0 && leader != me && duty == Duty::Fight && q.order != Order::Reserve) {
            const double away = apart(of(b.fighters, leader).at, f.at);
            const double m = away < (f.duty == Duty::Regroup ? kFarFromLeader / 2 : kFarFromLeader)
                                 ? -1
                                 : 0.35 + 0.25 * std::min(1.0, away / (2 * kFarFromLeader)) - 0.6 * f.pressure +
                                       (f.duty == Duty::Regroup ? kResolve : 0) + (f.target < 0 && d > 30 ? 0.15 : 0);
            if (m > best && now >= f.shuns) best = m, duty = Duty::Regroup, who = leader;
        }
        if (duty != f.duty || (duty != Duty::Fight && duty != Duty::Regroup && who != f.patient)) {
            if (f.patient >= 0 && of(helper, f.patient) == me) of(helper, f.patient) = -1;
            f.duty = duty, f.chosen = now, f.patient = -1, f.way = {};
            if (f.activity == Activity::Treating || f.activity == Activity::Dragging) f.activity = Activity::Waiting;
            if (duty == Duty::Fight) f.goal = f.at;
            if (duty == Duty::Aid || duty == Duty::Dress) {
                f.patient = who, of(helper, who) = me, f.since = now;
                f.goal = of(b.fighters, who).at;
                const double way = of(b.fighters, who).at.h + 1.57;
                f.goal.x += 0.9 * std::cos(way), f.goal.y += 0.9 * std::sin(way);
                f.activity = Activity::Running;
            }
        }
        if (f.duty != Duty::Regroup) return;
        // Not onto the leader's feet, but to a place of one's own behind or beside them.
        const Combatant& l = of(b.fighters, who);
        const double way = l.at.h + 3.14159265 + (me % 5 - 2) * 0.55;
        for (const double far : {4.0, 2.5, 6.0}) {
            Spot p = l.at;
            p.x += far * std::cos(way), p.y += far * std::sin(way);
            if (env.free(p) && !taken(p, me) && !shunned(f, p)) return void(f.goal = p);
        }
        f.goal = l.at;
    }
    /// Help for somebody: there, out of the line of fire if they lie in it, and then the dressing. True while it goes on.
    bool duties(int me, int threat, double d, double slow) {
        Combatant& f = of(b.fighters, me);
        const auto done = [&] {
            if (f.patient >= 0 && of(helper, f.patient) == me) of(helper, f.patient) = -1;
            f.patient = -1, f.duty = Duty::Fight, f.chosen = f.think = now, f.activity = Activity::Waiting, f.goal = f.at,
            f.way = {};
        };
        const auto waits = [&](const Combatant& x) {
            return f.duty == Duty::Aid ? x.activity == Activity::Down && !x.stable : x.able() && !x.dressed;
        };
        if (f.patient >= 0 && !waits(of(b.fighters, f.patient))) done();
        const bool busy = f.activity == Activity::Treating || f.activity == Activity::Dragging;
        if (!busy && now >= f.think) weigh(me, threat, d);
        if (f.patient < 0) return false;
        Combatant& x = of(b.fighters, f.patient);
        const int patient = f.patient;
        if (!roleOf(f).medic && f.pressure > 0.8 && f.activity != Activity::Treating) return done(), false; // not now
        if (f.activity == Activity::Dragging) {
            // Backwards, with the eyes on the danger. The one who is pulled comes behind.
            const Spot before = f.at;
            const double left = env.move(f.key, f.at, f.goal, kDragPace * (1 - 0.3 * f.wound));
            f.walked += std::hypot(f.at.x - before.x, f.at.y - before.y);
            const double way = std::atan2(x.at.y - f.at.y, x.at.x - f.at.x);
            Spot behind = x.at;
            behind.x = f.at.x + 0.9 * std::cos(way), behind.y = f.at.y + 0.9 * std::sin(way), behind.h = way + 3.14159265;
            if (env.free(behind)) x.at = behind, x.goal = behind, near.moved(patient, behind);
            f.at.h = way, f.posture = Posture::Crouched;
            if (left > 0.6 && now - f.since < 14 && !f.way.none(left, now, 0.5, 4)) return true;
            f.activity = Activity::Treating, f.posture = Posture::Kneeling, f.since = now;
            tell(EventKind::Aid, me, patient);
            return true;
        }
        if (f.activity != Activity::Treating) {
            const Spot before = f.at;
            if (f.duty == Duty::Dress) f.goal = x.at;
            const double left = go(me, 3.6 * slow);
            f.walked += std::hypot(f.at.x - before.x, f.at.y - before.y), f.settled = now;
            f.posture = Posture::Standing, f.activity = Activity::Running;
            if (left < 0.7 || apart(f.at, x.at) < 1.3) {
                f.since = now, f.way = {};
                f.at.h = std::atan2(x.at.y - f.at.y, x.at.x - f.at.x);
                if (f.duty == Duty::Aid && !x.pulled && threat >= 0 && d < 70) {
                    const Spot foe = of(b.fighters, threat).at;
                    Spot p;
                    if (env.shelter(x.at, foe) < 0.35 && sees(foe, x.at) && shelterNear(me, x.at, foe, 11, p)) {
                        x.pulled = true, f.goal = p, f.activity = Activity::Dragging;
                        tell(EventKind::Drag, me, patient);
                        return true;
                    }
                }
                f.activity = Activity::Treating, f.posture = Posture::Kneeling;
                tell(EventKind::Aid, me, patient);
            } else if (f.way.none(left, now, 1, kPatience) || now - f.since > 60) {
                done(), stuck(f);
                f.shunX = x.at.x, f.shunY = x.at.y, f.think = now + 2;
            }
            return true;
        }
        if (f.duty == Duty::Dress) {
            if (apart(f.at, x.at) > 2.5) return done(), false; // they had to go on
            if (now - f.since < kDresses) return true;
            x.dressed = true, x.wound *= 0.55, x.nerve = clamp01(x.nerve + 0.08);
            tell(EventKind::Dressed, me, patient);
            return done(), false;
        }
        if (now - f.since < (roleOf(f).medic ? kTreats : 2 * kTreats)) return true;
        x.stable = true;
        tell(EventKind::Stabilised, me, patient);
        return done(), false;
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
        const int leader = leaderOf(f);
        const bool led = leader >= 0 && leader != me && apart(of(b.fighters, leader).at, f.at) < 25;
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
                letGo(me);
                f.activity = Activity::Surrendered, f.posture = me % 3 ? Posture::Kneeling : Posture::Standing;
                f.since = now, f.goal = f.at, f.target = -1, f.drawn = false, b.changed = now;
                return tell(EventKind::Surrender, me, threat);
            }
            f.activity = Activity::FallingBack, f.goal = q.start, f.since = now, f.target = -1, f.duty = Duty::Fight, f.way = {};
            letGo(me);
            tell(EventKind::FallBack, me, threat);
        }
        const double slow = (1 - 0.45 * std::min(1.0, f.wound)) * role.pace;
        if (f.activity == Activity::FallingBack) {
            f.posture = Posture::Standing;
            Spot before = f.at;
            const double left = go(me, 4.2 * slow);
            f.walked += std::hypot(f.at.x - before.x, f.at.y - before.y);
            if (left > 3 && now - f.since < 90) {
                if (f.way.none(left, now, 1, kPatience)) aside(me, foe);
                return;
            }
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
        if (duties(me, threat, d, slow)) return;
        if (f.activity == Activity::Reloading && now < f.next) return;
        if (now >= f.think) {
            f.think = now + 2 + rng.index(2);
            f.target = f.drawn ? choose(f) : -1;
            if (f.duty == Duty::Regroup)
                f.since = now;
            else if (apart(f.at, f.goal) < 0.7 || now - f.since > 9)
                decide(me, threat), f.since = now;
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
            go(me, std::min(metres, std::max(0.4, left)));
            const double gone = std::hypot(f.at.x - before.x, f.at.y - before.y);
            f.walked += gone, f.settled = now;
            f.activity = metres > 2.5 ? Activity::Running : Activity::Walking;
            f.posture = close && !inside ? Posture::Crouched : Posture::Standing;
            if (gone < 0.05 || f.way.none(left - gone, now, 1, kPatience)) stuck(f); // no way through, or round in circles
            if (close || inside) { // looks where the danger is and not where the feet go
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
    /// Whoever was pushed a little while standing stays where that took them instead of walking back into the other one.
    static void rests(Combatant& f) {
        if (f.activity != Activity::FallingBack && f.patient < 0 && std::hypot(f.goal.x - f.at.x, f.goal.y - f.at.y) < 1.2)
            f.goal = f.at;
    }
    /// Nobody stands where somebody else stands.
    void separate() {
        std::vector<int> by;
        for (size_t i = 0; i < b.fighters.size(); ++i) {
            by.clear();
            near.around(b.fighters[i].at, 4 * kApart, [&](int j) {
                if (j > static_cast<int>(i) && !beyond(b.fighters[i].at, of(b.fighters, j).at, 4 * kApart)) by.push_back(j);
            });
            std::sort(by.begin(), by.end());
            for (const int other : by) {
                const size_t j = static_cast<size_t>(other);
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
                const auto yield = [&](Combatant& f, int who, const Spot& to) {
                    if (!f.able() || !env.free(to) || !env.sees(f.at, to)) return false;
                    f.at.x = to.x, f.at.y = to.y, near.moved(who, to), rests(f);
                    return true;
                };
                const bool one = yield(x, static_cast<int>(i), p), two = yield(y, other, r);
                if (one || two) continue;
                for (const double turn : {1.57, -1.57}) { // a wall on both sides: along it
                    Spot q = y.at;
                    q.x += 2 * push * std::cos(way + turn), q.y += 2 * push * std::sin(way + turn);
                    if (yield(y, other, q)) break;
                }
            }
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
    Scene s{
        b, roles, env, rng, now, out, {}, std::vector<int>(b.sides.size()), std::vector<int>(b.sides.size()), Near(b.fighters)};
    for (const Combatant& f : b.fighters) ++of(s.came, f.side), of(s.able, f.side) += f.able();
    s.helper.assign(b.fighters.size(), -1);
    for (int i = 0; i < static_cast<int>(b.fighters.size()); ++i)
        if (const Combatant& f = of(b.fighters, i); f.able() && f.patient >= 0) of(s.helper, f.patient) = i;
    for (int i = 0; i < static_cast<int>(b.sides.size()); ++i) s.command(i);
    const int all = static_cast<int>(b.fighters.size());
    const int from = static_cast<int>(now % all); // nobody is always the first to shoot
    for (int i = 0; i < all; ++i) {
        const int me = (from + i) % all;
        s.act(me), s.near.moved(me, of(b.fighters, me).at);
    }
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

void Field::arrange() {
    cells_.clear(), nx_ = ny_ = 0;
    if (boxes.empty()) return;
    double x1 = -1e18, y1 = -1e18;
    x0_ = y0_ = 1e18;
    for (const Box& k : boxes)
        x0_ = std::min(x0_, k.x - k.w / 2), x1 = std::max(x1, k.x + k.w / 2), y0_ = std::min(y0_, k.y - k.d / 2),
        y1 = std::max(y1, k.y + k.d / 2);
    nx_ = std::clamp(1 + static_cast<int>((x1 - x0_) / kCell), 1, 256);
    ny_ = std::clamp(1 + static_cast<int>((y1 - y0_) / kCell), 1, 256);
    cells_.resize(static_cast<size_t>(nx_ * ny_));
    const auto place = [](double v, int n) { return static_cast<int>(std::clamp(v / kCell, 0.0, n - 1.0)); };
    for (size_t i = 0; i < boxes.size(); ++i) {
        const Box& k = boxes[i];
        for (int y = place(k.y - k.d / 2 - y0_, ny_); y <= place(k.y + k.d / 2 - y0_, ny_); ++y)
            for (int x = place(k.x - k.w / 2 - x0_, nx_); x <= place(k.x + k.w / 2 - x0_, nx_); ++x)
                of(cells_, y * nx_ + x).push_back(static_cast<int>(i));
    }
}
/// Whether `f` is true for a box on the way from one corner to the other. Large ones may be asked about more than once.
template <class F> bool Field::any(double ax, double ay, double bx, double by, F&& f) const {
    if (cells_.empty()) return std::any_of(boxes.begin(), boxes.end(), f);
    const auto place = [](double v, int n) { return static_cast<int>(std::clamp(v / kCell, 0.0, n - 1.0)); };
    const int from = place(std::min(ay, by) - y0_, ny_), to = place(std::max(ay, by) - y0_, ny_);
    for (int y = from; y <= to; ++y)
        for (int x = place(std::min(ax, bx) - x0_, nx_); x <= place(std::max(ax, bx) - x0_, nx_); ++x)
            for (const int i : of(cells_, y * nx_ + x))
                if (f(of(boxes, i))) return true;
    return false;
}

bool Field::sees(const Spot& a, const Spot& b) const {
    const auto hides = [&](const Box& k) { return k.high && cuts(k, a, b); };
    if (cells_.empty() || std::abs(b.x - a.x) < kCell) return !any(a.x, a.y, b.x, b.y, hides);
    // Column by column, only as high as the line is there.
    const double slope = (b.y - a.y) / (b.x - a.x);
    const Spot &l = a.x < b.x ? a : b, &r = a.x < b.x ? b : a;
    for (double x = l.x; x < r.x;) {
        const double edge = std::floor((x - x0_) / kCell + 1) * kCell + x0_, next = std::min(r.x, std::max(edge, x + 1e-6));
        if (any(x, l.y + slope * (x - l.x), next, l.y + slope * (next - l.x), hides)) return false;
        x = next;
    }
    return true;
}
bool Field::free(const Spot& p) const {
    return std::abs(p.x) < half && std::abs(p.y) < half &&
           !any(p.x - 0.3, p.y - 0.3, p.x + 0.3, p.y + 0.3, [&](const Box& k) { return within(k, p, 0.3); });
}
double Field::move(int64_t, Spot& me, const Spot& goal, double metres) {
    const double left = std::hypot(goal.x - me.x, goal.y - me.y);
    if (left < 1e-6) return 0;
    const double way = std::atan2(goal.y - me.y, goal.x - me.x), step = std::min(metres, left);
    for (const double turn : {0.0, 0.4, -0.4, 0.8, -0.8, 1.2, -1.2, 1.6, -1.6}) {
        Spot p = me;
        p.x += step * std::cos(way + turn), p.y += step * std::sin(way + turn), p.h = way + turn;
        if (!free(p) || any(me.x, me.y, p.x, p.y, [&](const Box& k) { return cuts(k, me, p); })) continue;
        me = p;
        break;
    }
    return std::hypot(goal.x - me.x, goal.y - me.y);
}
double Field::shelter(const Spot& me, const Spot& from) const {
    double best = 0;
    any(me.x - 1.6, me.y - 1.6, me.x + 1.6, me.y + 1.6, [&](const Box& k) {
        if (within(k, me, 1.6) && cuts(k, me, from)) best = std::max(best, k.high ? 0.9 : 0.7);
        return false;
    });
    if (best > 0) return best;
    // At a corner: somebody a step aside would be hidden.
    const bool corner = any(me.x - 1.2, me.y - 1.2, me.x + 1.2, me.y + 1.2, [&](const Box& k) {
        if (!k.high || !within(k, me, 1.2)) return false;
        Spot in = me;
        in.x += k.x > me.x ? 0.9 : -0.9, in.y += k.y > me.y ? 0.9 : -0.9;
        return cuts(k, in, from);
    });
    return corner ? 0.6 : 0;
}
void Field::shelters(const Spot& me, const Spot& threat, double reach, std::vector<Spot>& out) const {
    std::vector<const Box*> round;
    any(me.x - reach - 1, me.y - reach - 1, me.x + reach + 1, me.y + reach + 1, [&](const Box& k) {
        round.push_back(&k);
        return false;
    });
    std::sort(round.begin(), round.end());
    round.erase(std::unique(round.begin(), round.end()), round.end());
    for (const Box* one : round) {
        const Box& k = *one;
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
