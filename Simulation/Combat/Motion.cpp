// SPDX-License-Identifier: Apache-2.0
// Walking and running. Every step is accepted only when a body fits along all of it, so nobody passes through anything.
#include "Combat/Engine.h"

#include <algorithm>
#include <cmath>

namespace metro::combat {

double Engine::distance(const Spot& a, const Spot& b) { return std::hypot(b.x - a.x, b.y - a.y) + (a.level == b.level ? 0 : 12); }

bool Engine::free(const Actor& a, const Spot& to, bool strict) const {
    for (const Actor& o : e.actors) {
        if (o.id == a.id || o.gone || o.at.level != to.level) continue;
        if (o.stair >= 0 && a.stair < 0) continue; // on the steps, where nobody else can get to
        const double next = std::hypot(o.at.x - to.x, o.at.y - to.y);
        if (next < 2 * kBody && (strict || next < std::hypot(o.at.x - a.at.x, o.at.y - a.at.y))) return false;
    }
    return true;
}

void Engine::plan(Actor& a) {
    a.planned = e.tick;
    a.path.clear();
    std::vector<Spot> avoid;
    if (a.stuckSince >= 0)
        for (const Actor& o : e.actors)
            if (o.id != a.id && !o.gone && o.at.level == a.at.level && std::hypot(o.vx, o.vy) < 0.3 && distance(a, o) < 6)
                avoid.push_back(o.at);
    int stair = -1;
    bool up = false;
    if (a.goal.level == a.at.level) {
        a.path = g.path(a.at, a.goal, avoid);
    } else if (g.stairTowards(a.at.level, a.goal.level, stair, up)) {
        const Stair& s = g.stairs[static_cast<size_t>(stair)];
        a.path = g.path(a.at, {s.x0, s.y0, a.at.level}, avoid);
    }
    if (a.path.empty() && distance(a.at, a.goal) > 0.4) a.going = false;
}

void Engine::move(Actor& a) {
    if (a.gone) return;
    if (a.down) { // whoever falls on the steps comes to rest at the nearer end of them
        a.vx = a.vy = 0;
        if (a.stair < 0) return;
        const Stair& s = g.stairs[static_cast<size_t>(a.stair)];
        const bool on = a.climbed > 0.5;
        const double length = std::hypot(s.x1 - s.x0, s.y1 - s.y0) * 1.25;
        const double next = std::clamp(a.climbed + (on ? 1 : -1) * 1.6 * kStep / length, 0.0, 1.0);
        const Spot end = on ? Spot{s.x1, s.y1, s.to} : Spot{s.x0, s.y0, s.from};
        const bool there = on ? next >= 1 : next <= 0;
        if (there && !free(a, end, true)) return;
        for (const Actor& o : e.actors) // not onto somebody who lies or stands there
            if (o.id != a.id && !o.gone && o.stair == a.stair && std::abs(o.climbed - next) * length < 0.85 &&
                std::abs(o.climbed - next) < std::abs(o.climbed - a.climbed))
                return;
        a.climbed = next;
        a.at.x = s.x0 + (s.x1 - s.x0) * next, a.at.y = s.y0 + (s.y1 - s.y0) * next;
        if (there) a.at = end, a.stair = -1, a.climbed = 0;
        return;
    }
    // Somebody who is led to another floor walks there behind the one who leads.
    const bool led = a.restrained && a.holder >= 0 && !who(a.holder).down && !who(a.holder).gone;
    const bool behind = led && a.stair < 0 && (who(a.holder).at.level != a.at.level || who(a.holder).stair >= 0);
    if (behind && (e.tick + a.id) % 8 == 0) {
        const Actor& h = who(a.holder);
        Spot to = h.at;
        if (h.stair >= 0) {
            const Stair& s = g.stairs[static_cast<size_t>(h.stair)];
            to = {s.x1, s.y1, s.to};
        }
        if (!a.going || distance(a.goal, to) > 1) go(a, to, false);
    }
    if (led && !behind && a.stair < 0) a.going = false;
    if (a.stair >= 0) { // one flight, one after the other
        const Stair& s = g.stairs[static_cast<size_t>(a.stair)];
        const double length = std::hypot(s.x1 - s.x0, s.y1 - s.y0) * 1.25;
        const double next = std::min(1.0, a.climbed + (e.tick < a.reelUntil ? 0 : (a.running ? 2.0 : 1.2)) * kStep / length);
        bool ok = true;
        for (const Actor& o : e.actors)
            if (o.id != a.id && !o.gone && o.stair == a.stair && o.climbed > a.climbed && (o.climbed - next) * length < 0.85)
                ok = false;
        const Spot end{s.x1, s.y1, s.to};
        if (next >= 1 && !free(a, end, true)) ok = false;
        const double hx = std::atan2(s.y1 - s.y0, s.x1 - s.x0);
        a.heading = wrap(a.heading + std::clamp(wrap(hx - a.heading), -0.6, 0.6));
        a.vx = a.vy = 0;
        if (!ok) return;
        a.vx = (s.x1 - s.x0) * (next - a.climbed) / kStep, a.vy = (s.y1 - s.y0) * (next - a.climbed) / kStep;
        a.climbed = next;
        a.at.x = s.x0 + (s.x1 - s.x0) * next, a.at.y = s.y0 + (s.y1 - s.y0) * next;
        if (next >= 1) a.at = end, a.stair = -1, a.climbed = 0, a.path.clear(), a.planned = -9999;
        return;
    }
    const bool fixed = e.tick < a.reelUntil || e.tick < a.stunUntil || (a.restrained && !behind);
    double wx = 0, wy = 0, want = 0;
    if (led && !behind) { // led along, half a step ahead of the one who holds them
        const Actor& h = who(a.holder);
        const double tx = h.at.x + std::cos(h.heading - 0.5) * 0.75, ty = h.at.y + std::sin(h.heading - 0.5) * 0.75;
        const double d = std::hypot(tx - a.at.x, ty - a.at.y);
        if (d > 0.12 && h.at.level == a.at.level) wx = (tx - a.at.x) / d, wy = (ty - a.at.y) / d, want = std::min(1.9, d * 3);
    } else if (a.going && !fixed) {
        const double left = distance(a.at, a.goal);
        if (left < 0.22) {
            a.going = false, a.path.clear(), a.stuckSince = -1;
        } else {
            if (a.path.empty() || (a.planned < e.tick - 30 && a.stuckSince >= 0 && a.stuckSince < e.tick - 10)) plan(a);
            while (!a.path.empty()) {
                const Spot& p = a.path.front();
                const double d = std::hypot(p.x - a.at.x, p.y - a.at.y);
                const bool last = a.path.size() == 1;
                if (d < (last ? 0.18 : 0.35) && (last || g.walkable(a.at, a.path[1]))) {
                    a.path.erase(a.path.begin());
                    if (!last) continue;
                    if (a.goal.level != a.at.level) { // at the foot of the steps
                        int stair = -1;
                        bool up = false;
                        if (!g.stairTowards(a.at.level, a.goal.level, stair, up)) break;
                        const bool busy = std::any_of(e.actors.begin(), e.actors.end(), [&](const Actor& o) {
                            return !o.gone && o.stair == stair && o.climbed < 0.3;
                        });
                        const Stair& s = g.stairs[static_cast<size_t>(stair)];
                        if (!busy && std::hypot(s.x0 - a.at.x, s.y0 - a.at.y) < 0.5) {
                            a.stair = stair, a.climbed = 0;
                            a.vx = a.vy = 0;
                            return;
                        }
                    }
                    break;
                }
                wx = (p.x - a.at.x) / std::max(d, 1e-6), wy = (p.y - a.at.y) / std::max(d, 1e-6);
                want = a.crouched ? 1.1 : a.running ? 4.3 * a.pace * (0.55 + 0.45 * std::min(1.0, a.stamina * 2)) : 1.45 * a.pace;
                want *= 0.45 + 0.55 * std::min(1.0, a.health * 1.4);
                if (a.raised > 0.5) want = std::min(want, 1.7);
                want = std::min(want, 0.4 + d * (last ? 2.5 : 5));
                break;
            }
        }
    }
    // Room for others: people who come close drift apart before they touch.
    double px = 0, py = 0;
    if (!fixed)
        for (const Actor& o : e.actors) {
            if (o.id == a.id || o.gone || o.at.level != a.at.level || o.holder == a.id || a.holder == o.id) continue;
            if (a.target == o.id && (a.intent == Intent::Aid || a.intent == Intent::Apprehend)) continue;
            const double dx = a.at.x - o.at.x, dy = a.at.y - o.at.y, d = std::hypot(dx, dy);
            if (d < 1.05 && d > 1e-4) {
                const double push = (1.05 - d) * 1.6;
                px += dx / d * push, py += dy / d * push;
                if (want > 0.3) px -= wy * push * 0.7, py += wx * push * 0.7; // both keep to the same side and so get past
            }
        }
    double gx = wx * want + px, gy = wy * want + py;
    if (!a.going && std::hypot(gx, gy) < 0.25) gx = gy = 0;
    const double ax = gx - a.vx, ay = gy - a.vy, change = std::hypot(ax, ay), most = 7.5 * kStep;
    const double k = change > most ? most / change : 1;
    double vx = a.vx + ax * k, vy = a.vy + ay * k;
    const double speed = std::hypot(vx, vy);
    bool moved = speed < 0.02;
    if (speed >= 0.02) {
        for (const double turn : {0.0, 0.6, -0.6, 1.2, -1.2}) {
            const double c = std::cos(turn), s = std::sin(turn), slow = 1 - std::abs(turn) * 0.35;
            const double tx = (vx * c - vy * s) * slow, ty = (vy * c + vx * s) * slow;
            const Spot to{a.at.x + tx * kStep, a.at.y + ty * kStep, a.at.level};
            if (!g.clear(to, kBody) || !g.walkable(a.at, to) || !free(a, to)) {
                // Closer to a wall than a planned way comes: still allowed as long as it leads away from it.
                if (!g.clear(to, kBody) || !free(a, to)) continue;
            }
            a.at = to;
            vx = tx, vy = ty, moved = true;
            break;
        }
        if (!moved) vx = vy = 0;
    }
    a.vx = vx, a.vy = vy;
    const double real = std::hypot(vx, vy);
    if (a.going && !fixed && (real < 0.25 || real < want * 0.2)) {
        if (a.stuckSince < 0) a.stuckSince = e.tick;
        if (e.tick - a.stuckSince > 45) { // somebody is in the way for good: think again, alone
            a.going = false, a.path.clear(), a.stuckSince = -1;
            a.think = e.tick, a.aloneUntil = e.tick + 60;
        }
    } else if (real > 0.6) {
        a.stuckSince = -1;
    }
    // Where they look: at whoever concerns them, otherwise where they go.
    double facing = a.heading;
    const bool watching =
        a.target >= 0 && a.target < static_cast<int>(e.actors.size()) && !(a.running && real > 2.2 && a.raised < 0.5);
    if (watching && !a.restrained) {
        const Actor& t = who(a.target);
        Spot at = t.at;
        for (const Belief& b : a.beliefs)
            if (b.who == a.target) at = b.at;
        if (std::hypot(at.x - a.at.x, at.y - a.at.y) > 0.2) facing = std::atan2(at.y - a.at.y, at.x - a.at.x);
    } else if (real > 0.35) {
        facing = std::atan2(vy, vx);
    }
    if (e.tick >= a.reelUntil && e.tick >= a.stunUntil) {
        const double turn = wrap(facing - a.heading), rate = 5.0 * kStep;
        a.heading = wrap(a.heading + std::clamp(turn, -rate, rate));
    }
    a.stamina = std::clamp(a.stamina + (real > 2.5 ? -0.022 : real > 0.6 ? 0.004 : 0.016) * kStep, 0.0, 1.0);
}

} // namespace metro::combat
