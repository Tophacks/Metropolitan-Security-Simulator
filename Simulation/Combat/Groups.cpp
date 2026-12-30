// SPDX-License-Identifier: Apache-2.0
// Leaders decide on what they themselves know and say it; the others hear it a moment later, if they are near enough, and go
// about it in their own way. A formation is a wish: every place in it is moved to where a person can stand, and people leave it
// when they must.
#include "Combat/Engine.h"

#include <algorithm>
#include <cmath>

namespace metro::combat {

void Engine::order(Group& b, Task task, const Spot& goal, int about) {
    const bool same = b.task == task && b.about == about && distance(b.goal, goal) < 4 && b.order > 0;
    if (same) return;
    Actor& l = who(b.leader);
    b.task = task, b.goal = goal, b.about = about, b.changed = e.tick, ++b.order;
    l.task = task, l.heard = b.order, l.talkUntil = e.tick + 14;
    cue(CueKind::Order, l, about, false, static_cast<int>(task));
    for (Actor& a : e.actors) {
        if (a.id == l.id || a.group != l.group || !active(a)) continue;
        if (l.side != Side::Officers && distance(a, l) > 30) continue; // no radio
        const int delay = e.rng.between(4, 16);
        a.hearAt = e.tick + delay;
    }
}

Formation Engine::shape(const Group& b) const {
    const Actor& l = who(b.leader);
    const bool fight = e.tick - e.shotAt < 80;
    if (fight && b.task != Task::Withdraw) return Formation::Independent;
    if (b.task == Task::Contain) return Formation::Perimeter;
    if (b.task == Task::Regroup || b.task == Task::Resume) return Formation::Close;
    if (b.task == Task::Search || b.task == Task::Assist || b.task == Task::Withdraw) return Formation::Independent;
    const double way = std::hypot(l.vx, l.vy) > 0.5 ? std::atan2(l.vy, l.vx) : std::atan2(b.goal.y - l.at.y, b.goal.x - l.at.x);
    const double left = g.reach(l.at, way - 1.5708, 9), right = g.reach(l.at, way + 1.5708, 9), width = left + right;
    if (width < 3.4) return Formation::Column;
    if (width < 8) return Formation::Staggered;
    if (distance(l.at, b.goal) < 18) return Formation::Line;
    return width > 15 ? Formation::Spread : Formation::Staggered;
}

bool Engine::place(const Actor& a, const Group& b, Spot& out) const {
    if (b.leader < 0 || b.formation == Formation::Independent) {
        if (b.leader < 0) return false;
        const Actor& l = who(b.leader); // near the leader, wherever there is room
        if (distance(a, l) < 7) return false;
    }
    const Actor& l = who(b.leader);
    int n = 0, count = 0; // which of the others they are
    for (const Actor& o : e.actors) {
        if (o.group != a.group || !active(o)) continue;
        if (o.id == b.leader) continue;
        if (o.id < a.id) ++n;
        ++count;
    }
    const double way = std::hypot(l.vx, l.vy) > 0.5   ? std::atan2(l.vy, l.vx)
                       : distance(l.at, b.goal) > 1.5 ? std::atan2(b.goal.y - l.at.y, b.goal.x - l.at.x)
                                                      : l.heading;
    const double side = n % 2 ? 1 : -1;
    const int row = n / 2 + 1;
    double back = 0, off = 0;
    switch (b.formation) {
    case Formation::Line:
        off = side * row * 2.1, back = 0.3 * row;
        break;
    case Formation::Column:
        back = 1.6 * (n + 1);
        break;
    case Formation::Staggered:
        back = 1.5 * (n + 1), off = side * 1.0;
        break;
    case Formation::Spread:
        off = side * row * 4.2, back = 1.8 * row;
        break;
    case Formation::Close:
        back = 0.9 * row, off = side * (0.9 + 0.2 * row);
        break;
    case Formation::Perimeter: {
        // Around the place, on their side of it, with an angle for each and shelter where there is some.
        const double from = std::atan2(l.at.y - b.goal.y, l.at.x - b.goal.x), turn = side * row * (count > 3 ? 0.7 : 0.9);
        double best = 1e9;
        bool found = false;
        for (const double r : {13.0, 10.0, 16.0, 7.5}) {
            Spot p{b.goal.x + std::cos(from + turn) * r, b.goal.y + std::sin(from + turn) * r, l.at.level};
            if (!g.nearestFree(p, 2)) continue;
            for (const Spot& s : g.shelters)
                if (s.level == p.level && distance(s, p) < 3 && g.exposure(b.goal, s, false) > 0.3) {
                    p = s;
                    break;
                }
            const double v = distance(a.at, p) + (g.exposure(b.goal, p, false) > 0 ? 0 : 12);
            if (v < best) best = v, out = p, found = true;
        }
        return found;
    }
    default:
        back = 2.0 * row, off = side * 1.6;
        break;
    }
    const double c = std::cos(way), s = std::sin(way);
    for (const double k : {1.0, 0.6, 0.25, 0.0}) { // narrower until it fits
        const Spot p{l.at.x - c * back - s * off * k, l.at.y - s * back + c * off * k, l.at.level};
        if (!g.reachable(p) || !g.clear(p, Ground::kClear) || !g.walkable(l.at, p)) continue;
        bool door = false;
        if (std::hypot(l.vx, l.vy) < 0.3)
            for (const Spot& d : g.doors) door = door || distance(d, p) < 0.8;
        if (door) continue;
        out = p;
        return true;
    }
    if (l.at.level != a.at.level || distance(a, l) > 2.5) { // behind, by the way the leader took
        out = l.at;
        const double d = std::max(0.1, std::hypot(a.at.x - l.at.x, a.at.y - l.at.y));
        if (l.at.level == a.at.level) out.x += (a.at.x - l.at.x) / d * 1.3, out.y += (a.at.y - l.at.y) / d * 1.3;
        return g.nearestFree(out, 2);
    }
    return false;
}

void Engine::lead(int index) {
    Group& b = e.groups[static_cast<size_t>(index)];
    if (b.leader < 0 || !active(who(b.leader))) { // the next one steps in
        int next = -1;
        for (const Actor& a : e.actors)
            if (a.group == index && active(a) &&
                (next < 0 || a.rank > who(next).rank || (a.rank == who(next).rank && a.judgement > who(next).judgement)))
                next = a.id;
        if (next < 0) {
            b.leader = -1;
            return;
        }
        const bool had = b.leader >= 0;
        b.leader = next, b.decided = 0;
        if (had) cue(CueKind::Leader, who(next));
        if (had && e.tick < b.changed + 30) return;
    }
    if (e.tick < b.decided) return;
    const int pause = e.rng.between(12, 28);
    b.decided = e.tick + pause;
    Actor& l = who(b.leader);
    if (l.stair >= 0) return;
    const Belief* f = foe(l);
    int fit_ = 0, hurt = 0, dry = 0, far = 0;
    for (const Actor& a : e.actors) {
        if (a.group != index) continue;
        if (!active(a)) {
            ++hurt;
            continue;
        }
        ++fit_;
        dry += a.firearm && a.loaded + a.spare == 0;
        far += a.id != l.id && a.intent != Intent::Aid && a.intent != Intent::Escort && distance(a, l) > 24;
    }
    const double risk = f ? danger(l, *f) : 0;
    if (l.side == Side::Officers) {
        int waiting = 0, foes = 0;
        for (const Belief& k : l.beliefs) {
            const Actor& o = who(k.who);
            if (o.side != Side::Opponents || o.gone || o.restrained || k.down) continue;
            if (k.yields)
                ++waiting;
            else
                foes += e.tick - k.seen < 200;
        }
        const int help = needsHelp(l);
        if (e.resolvedAt > 0) {
            // After shots somebody may be lying where nobody has looked.
            const bool sweep = e.shots > 0 && e.tick > e.resolvedAt + 30 && e.tick < e.resolvedAt + 900;
            if (sweep && b.task != Task::Search && b.changed < e.resolvedAt + 30) b.searched.clear();
            if (help >= 0)
                order(b, Task::Assist, who(help).at, help);
            else if (sweep && b.searched.size() < g.places.size())
                order(b, Task::Search, {e.x, e.y, 0}, -1);
            else if (far && e.tick < e.resolvedAt + 250)
                order(b, Task::Regroup, l.at, -1);
            else
                order(b, Task::Resume, nearestWay(l, nullptr), -1);
        } else if (hurt + dry > fit_ && risk > 0.4) {
            order(b, Task::Withdraw, nearestWay(l, f ? &f->at : nullptr), -1);
        } else if (f && risk > 0.5) {
            order(b, Task::Respond, f->at, f->who);
        } else if (f && f->sees && f->armed > 0.5) {
            order(b, Task::Contain, f->at, f->who);
        } else if (f && f->sees) {
            order(b, Task::Respond, f->at, f->who);
        } else if (help >= 0) {
            order(b, Task::Assist, who(help).at, help);
        } else if (waiting) {
            order(b, Task::Hold, l.at, -1);
        } else if (far > 1) {
            order(b, Task::Regroup, l.at, -1);
        } else if (f && e.tick - f->seen < 120) {
            order(b, Task::Pursue, f->at, f->who);
        } else {
            // To where it was reported, then through the places around it.
            Spot spot{e.x, e.y, 0};
            if (!g.nearestFree(spot, 4)) { // inside a house: to the nearest door of it
                double least = 1e9;
                const Spot middle = spot;
                for (const Spot& d : g.doors) {
                    Spot p = d;
                    const double v = distance(d, middle) + 0.3 * distance(d, l.at);
                    if (d.level == 0 && v < least && g.nearestFree(p, 2)) least = v, spot = p;
                }
            }
            if (b.searched.empty() && distance(l.at, spot) > 14 && !f)
                order(b, Task::Move, spot, -1);
            else if (b.task != Task::Search)
                order(b, Task::Search, f ? f->at : l.at, -1);
            if (b.task == Task::Search && b.searched.size() >= g.places.size()) b.searched.clear();
        }
        // More people, when there are too few of them.
        if (b.asked == 0 && e.resolvedAt == 0 && (risk > 0.5 || hurt > 0) && (foes + 1 >= fit_ || hurt > 0 || l.stress > 0.6)) {
            b.asked = e.tick;
            tell(l, true);
        }
    } else if (l.side == Side::Opponents) {
        const Spot away = nearestWay(l, f ? &f->at : nullptr);
        if (f && risk > 0.3 && l.aggression * 0.6 + l.resolve * 0.5 > 0.55)
            order(b, Task::Respond, f->at, f->who);
        else if (f)
            order(b, Task::Withdraw, away, -1);
        else if (far)
            order(b, Task::Regroup, l.at, -1);
        else if (e.tick > 900)
            order(b, Task::Move, away, -1); // long enough here
        else
            order(b, Task::Hold, l.at, -1);
        if (b.asked == 0 && f && hurt > 0) b.asked = e.tick;
    } else if (b.order == 0) {
        order(b, Task::Withdraw, nearestWay(l, nullptr), -1);
    }
    const Formation next = shape(b);
    if (next != b.formation && fit_ > 1) {
        b.formation = next;
        cue(CueKind::Formation, l, -1, false, static_cast<int>(next));
    }
}

/// People who were called for and come from the edge. In the city it is the control room that sends them.
void Engine::reinforcements() {
    if (!e.staged) return;
    for (int s = 0; s < 2; ++s) {
        int& left = e.reserve[static_cast<size_t>(s)];
        int64_t& due = e.coming[static_cast<size_t>(s)];
        if (left <= 0 || e.resolvedAt > 0) continue;
        if (due == 0) {
            for (const Group& b : e.groups)
                if (static_cast<int>(b.side) == s && b.asked > 0 && due == 0) {
                    const int wait = e.rng.between(120, 260);
                    due = e.tick + wait;
                }
            continue;
        }
        if (e.tick < due) continue;
        const Actor* like = nullptr;
        for (const Actor& a : e.actors)
            if (static_cast<int>(a.side) == s) like = &a;
        due = e.tick + 200;
        if (!like || e.ways.empty()) continue;
        const Actor pattern = *like;
        const Spot at = e.ways[static_cast<size_t>(e.rng.index(static_cast<int>(e.ways.size())))];
        for (int i = 0; i < 2 && left > 0; ++i, --left) {
            Actor a;
            a.side = pattern.side, a.dress = pattern.dress, a.protection = pattern.protection, a.at = at;
            a.look = e.rng.index(1000);
            a.skill = e.rng.range(0.35, 0.8), a.judgement = e.rng.range(0.35, 0.9), a.courage = e.rng.range(0.35, 0.9);
            a.restraint = e.rng.range(0.3, 0.9), a.tact = e.rng.range(0.3, 0.8), a.pace = e.rng.range(0.9, 1.1);
            a.aggression = s == 1 ? e.rng.range(0.4, 0.9) : 0, a.resolve = e.rng.range(0.5, 0.8);
            a.firearm = true, a.loaded = 12, a.spare = 2, a.device = s == 0, a.charges = s == 0 ? 2 : 0;
            const int id = join(std::move(a));
            if (id < 0) continue;
            for (const Belief& b : pattern.beliefs) // told on the way
                if (b.who != id && who(b.who).side != who(id).side) {
                    Belief c = b;
                    c.sees = false, c.sure *= 0.7;
                    who(id).beliefs.push_back(c);
                }
            cue(CueKind::Reinforced, who(id));
            ++e.reinforced;
        }
        form(static_cast<Side>(s));
    }
}

} // namespace metro::combat
