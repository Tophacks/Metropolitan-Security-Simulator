// SPDX-License-Identifier: Apache-2.0
// What each person decides for themselves. Every possible intention gets a value from what they believe, how they are and what
// the leader has asked for, with an uncertainty that is larger for those with poor judgement; the highest wins.
#include "Combat/Engine.h"

#include <algorithm>
#include <cmath>

namespace metro::combat {

void Engine::go(Actor& a, const Spot& to, bool run) {
    if (!a.going || distance(a.goal, to) > 0.5) a.path.clear(), a.planned = -9999, a.stuckSince = -1;
    a.goal = to, a.going = true;
    a.running = run && a.stamina > 0.12;
    a.crouched = false;
}

void Engine::stay(Actor& a) {
    a.going = false, a.running = false;
    a.path.clear();
}

void Engine::giveUp(Actor& a) {
    if (a.yielded) return;
    a.yielded = true, a.intent = Intent::Surrender, a.force = Force::None;
    a.wanted = a.drawn = Tool::None, a.switchUntil = a.reloadUntil = 0, a.covered = a.hasPeek = a.out = false;
    a.crouched = false, a.target = -1;
    stay(a);
    cue(CueKind::GiveUp, a);
    for (ForceRecord& r : e.records)
        if (r.target == a.id && r.outcome.empty()) r.outcome = "gave up";
}

Spot Engine::nearestWay(const Actor& a, const Spot* away) const {
    Spot best = a.at;
    double least = 1e9;
    for (const Spot& w : e.ways) {
        double v = distance(a.at, w);
        if (away) v -= 1.3 * distance(*away, w);
        if (v < least) least = v, best = w;
    }
    return best;
}

/// The nearest one lying there whom nobody is looking after, as far as they can tell.
int Engine::needsHelp(const Actor& a) const {
    int best = -1;
    double least = 45;
    for (const Belief& b : a.beliefs) {
        const Actor& o = who(b.who);
        if (!b.down || o.aided || o.gone || (a.side != Side::Officers && o.side != a.side)) continue;
        double d = distance(a.at, b.at) + (o.side == a.side ? 0 : 8) - (a.target == o.id && a.intent == Intent::Aid ? 8 : 0);
        for (const Actor& c : e.actors)
            if (c.id != a.id && fit(c) && c.intent == Intent::Aid && c.target == o.id) d += 100;
        if (d < least) least = d, best = o.id;
    }
    return best;
}

/// Somebody who can be taken: has given up, is stunned, or is close by with empty hands.
int Engine::canTake(const Actor& a) const {
    int best = -1;
    double least = 40;
    for (const Belief& b : a.beliefs) {
        const Actor& o = who(b.who);
        if (o.side != Side::Opponents || o.restrained || o.gone || b.down || e.tick - b.seen > 100) continue;
        const double far = distance(a.at, b.at);
        const bool easy = b.yields || (e.tick < o.stunUntil && b.sees && far < 9);
        if (!easy && !(b.armed < 0.35 && b.sees && far < 9)) continue;
        double d = far + (easy ? 0 : 6) - (a.target == o.id && a.intent == Intent::Apprehend ? 6 : 0);
        int others = 0;
        for (const Actor& c : e.actors)
            others += c.id != a.id && fit(c) && c.side == a.side && c.intent == Intent::Apprehend && c.target == o.id;
        d += others >= (b.yields ? 1 : 2) ? 100 : 0;
        if (d < least) least = d, best = o.id;
    }
    return best;
}

/// Goes to a place where `from` cannot reach them, if there is one that nobody else has chosen. With `fight` it must also be one
/// to look out from.
bool Engine::toShelter(Actor& a, const Spot& from, double most, bool fight) {
    double least = 1e9;
    Spot best, peek;
    bool found = false, has = false;
    const double now = distance(a.at, from);
    for (const Spot& s : g.shelters) {
        if (s.level != a.at.level) continue;
        const double d = distance(a.at, s);
        if (d > most || g.exposure(from, s, true) > 0.12) continue;
        const double there = distance(s, from);
        if (there < 4 || (there < now - 7 && there < 9)) continue;
        bool taken = false;
        for (const Actor& o : e.actors)
            if (o.id != a.id && !o.gone && (distance(o.at, s) < 0.9 || (o.going && distance(o.goal, s) < 0.9))) taken = true;
        if (taken) continue;
        double v = d + std::abs(there - 16) * 0.2 + (g.walkable(a.at, s) ? 0 : 3);
        if (v > least) continue;
        // Where to look out from: by standing up, or half a step to one side.
        Spot out = s;
        bool can = g.exposure(from, s, false) > 0.3;
        if (!can) {
            const double c = std::atan2(from.y - s.y, from.x - s.x);
            for (const double side : {1.5708, -1.5708}) {
                for (const double step : {0.6, 1.0, 1.4}) {
                    const Spot p{s.x + std::cos(c + side) * step, s.y + std::sin(c + side) * step, s.level};
                    if (can || !g.reachable(p) || !g.clear(p, kBody + 0.02) || !g.walkable(s, p)) continue;
                    if (g.exposure(from, p, false) > 0.3) out = p, can = true;
                }
            }
        }
        if (fight && !can) v += 14;
        if (v >= least) continue;
        least = v, best = s, peek = out, has = can, found = true;
    }
    if (!found) return false;
    if (!a.covered || distance(a.goal, best) > 0.5 || !a.going) go(a, best, true);
    a.covered = true, a.hasPeek = has, a.peek = peek, a.out = false;
    a.goal = best;
    a.peekUntil = e.tick + 8;
    return true;
}

double Engine::line(const Actor& a) { return 0.6 + 0.3 * (a.restraint - 0.5); }

void Engine::judge(Actor& a) {
    a.force = Force::None;
    const Belief* b = foe(a);
    if (!b) {
        if (e.tick - a.firedAt > 40 && !threatened(a)) a.wanted = Tool::None;
        return;
    }
    const double risk = danger(a, *b), far = distance(a.at, b->at);
    if (a.side == Side::Opponents) {
        const double will = 0.55 * a.aggression + 0.35 * a.resolve + (e.tick - a.hurtAt < 60 ? 0.1 : 0) + (risk > 0.6 ? 0.1 : 0);
        if (a.firearm && a.loaded + a.spare > 0 && will > 0.5) {
            a.wanted = Tool::Lethal;
            if (b->sees && far < 45 && (a.aggression > 0.7 || risk > 0.4)) a.force = Force::Lethal;
        }
        return;
    }
    if (a.side == Side::Bystanders) return;
    if (risk > line(a) && a.firearm && a.loaded + a.spare > 0) {
        a.wanted = Tool::Lethal;
        if (b->sees || e.tick - b->seen < 30) a.force = Force::Lethal;
        return;
    }
    // Being armed is reason to be ready, never on its own to use it.
    if (b->armed > 0.5 && a.firearm)
        a.wanted = Tool::Lethal;
    else if (a.device && a.charges > 0 && b->hostile > 0.3 && far < 15)
        a.wanted = Tool::LessLethal;
    else if (b->armed < 0.35 && e.tick - a.firedAt > 60)
        a.wanted = Tool::None;
    if (!b->sees) return;
    if (a.wanted == Tool::LessLethal && far < 7 && b->hostile > 0.35)
        a.force = Force::LessLethal;
    else if (b->armed < 0.35 && far < 2)
        a.force = Force::Physical;
    else if (far < 35)
        a.force = Force::Verbal;
}

void Engine::think(Actor& a) {
    const int pause = e.rng.between(6, 16);
    a.think = e.tick + pause;
    if (a.gone || a.down || a.stair >= 0) return;
    if (a.restrained || a.yielded) {
        a.target = -1, a.force = Force::None;
        a.intent = Intent::Surrender;
        if (!a.restrained && !a.going) a.running = false;
        return;
    }
    const Belief* b = foe(a);
    const Group* mine = groupOf(a);
    const bool follows = mine && e.tick >= a.aloneUntil && a.heard > 0;
    const bool under = threatened(a);
    const double risk = b ? danger(a, *b) : 0, far = b ? distance(a.at, b->at) : 99;
    const int help = needsHelp(a), take = a.side == Side::Officers ? canTake(a) : -1;
    judge(a);

    double value[static_cast<int>(Intent::Count)] = {};
    const auto v = [&](Intent i) -> double& { return value[static_cast<int>(i)]; };
    v(Intent::Observe) = 0.2;
    v(Intent::Hold) = 0.22 + (follows && (a.task == Task::Hold || a.task == Task::Contain || a.task == Task::Observe) ? 0.15 : 0);
    int near = 0, mates = 0;
    for (const Belief& c : a.beliefs) {
        const Actor& o = who(c.who);
        if (c.down || c.yields || e.tick - c.seen > 80 || distance(a.at, c.at) > 40) continue;
        (o.side == a.side ? mates : near) += o.side == Side::Bystanders ? 0 : 1;
    }
    const bool empty = a.firearm && a.loaded + a.spare == 0;
    if (a.side == Side::Officers) {
        if (b && (b->sees || risk > 0.3)) v(Intent::Engage) = 0.45 + 0.3 * risk + 0.1 * a.duty;
        if (b && under && !a.covered) v(Intent::Shelter) = 0.8 - 0.25 * a.courage + 0.3 * a.stress;
        if (b && !b->sees && e.tick - b->seen > 15 && e.tick - b->seen < 200 && !under)
            v(Intent::Pursue) = 0.3 + 0.25 * a.courage + (follows && a.task == Task::Pursue ? 0.25 : 0);
        if (follows && a.task == Task::Search) v(Intent::Search) = 0.55 + 0.1 * a.duty;
        if (follows && !under &&
            (a.task == Task::Move || a.task == Task::Contain || a.task == Task::Respond || a.task == Task::Pursue))
            v(Intent::Move) = 0.42 + 0.2 * a.duty;
        if (follows && a.task == Task::Regroup) v(Intent::Regroup) = 0.6 + 0.1 * a.duty;
        if (follows && a.task == Task::Withdraw) v(Intent::Withdraw) = 0.75;
        if (help >= 0) v(Intent::Aid) = (under ? 0.35 : 0.72) + 0.2 * a.duty + (follows && a.task == Task::Assist ? 0.1 : 0);
        if (take >= 0) v(Intent::Apprehend) = (risk > 0.5 && b && b->who != take ? 0.35 : 0.8) + 0.1 * a.duty;
        if (a.health < 0.55 || empty)
            v(Intent::Withdraw) = std::max(v(Intent::Withdraw), 0.6 + 0.4 * (0.6 - a.health) + 0.2 * a.stress);
        if (under && a.stress > a.courage + 0.4) v(Intent::Disengage) = 0.5 + 0.5 * a.stress;
        for (const Actor& o : e.actors)
            if (o.restrained && !o.gone && o.holder == a.id) v(Intent::Escort) = 1.5;
        if (b && b->sees && e.tick - a.talkUntil > 60 && mine) v(Intent::Communicate) = 0.35 + 0.15 * a.tact;
    } else if (a.side == Side::Opponents) {
        const double odds = static_cast<double>(near) / (mates + 1);
        const double will = 0.6 * a.resolve + 0.4 * a.aggression - 0.08 * std::max(0.0, odds - 1) - 0.25 * a.stress;
        if (b && a.force == Force::Lethal) v(Intent::Engage) = 0.45 + 0.5 * std::max(0.0, will);
        if (b && under && !a.covered) v(Intent::Shelter) = 0.7 + 0.25 * a.stress - 0.2 * a.courage;
        v(Intent::Withdraw) = 0.2 +
                              (b              ? 0.55 * (1 - std::clamp(will, 0.0, 1.0))
                               : e.tick > 900 ? 0.25
                                              : 0) +
                              (empty ? 0.25 : 0) + (follows && a.task == Task::Withdraw ? 0.15 : 0);
        if (follows && !under && (a.task == Task::Move || a.task == Task::Regroup)) v(Intent::Move) = 0.5;
        if (help >= 0 && !under) v(Intent::Aid) = 0.35 + 0.3 * a.duty;
        if (b && far < 30 && !(e.tick - a.firedAt < 20))
            v(Intent::Surrender) = 1.05 - 1.6 * std::max(0.0, a.resolve) - 0.35 * a.aggression + (empty ? 0.2 : 0) +
                                   (far < 6 ? 0.1 : 0) + (a.health < 0.6 ? 0.15 : 0) + 0.05 * std::max(0.0, odds - 1);
    } else {
        v(Intent::Withdraw) = under || b ? 0.8 : 0.35;
        if (under) v(Intent::Shelter) = 0.45 + 0.4 * a.stress;
    }
    if (v(a.intent) > 0) v(a.intent) += 0.08; // one does not change one's mind for nothing
    Intent best = Intent::Observe;
    double most = -1;
    for (int i = 0; i < static_cast<int>(Intent::Count); ++i) {
        const double noise = e.rng.range(-1, 1);
        if (value[i] <= 0) continue;
        const double x = value[i] + noise * 0.16 * (1.15 - a.judgement);
        if (x > most) most = x, best = static_cast<Intent>(i);
    }
    // Busy hands are not lifted without a reason.
    if (a.workOn >= 0 && e.tick < a.workUntil && e.tick - a.hurtAt > 10 &&
        (a.intent == Intent::Aid || a.intent == Intent::Apprehend) && risk < 0.75)
        best = a.intent;
    if (best != a.intent) a.workOn = -1;
    const bool changed = best != a.intent;
    a.intent = best;
    a.target = b ? b->who : -1;
    if (best != Intent::Shelter && best != Intent::Engage && best != Intent::Hold && best != Intent::Observe &&
        best != Intent::Communicate)
        a.covered = a.hasPeek = a.out = false;

    switch (best) {
    case Intent::Surrender:
        giveUp(a);
        break;
    case Intent::Shelter:
        if (!toShelter(a, b->at, 20, false)) { // nothing near: away from there
            Spot to{a.at.x + (a.at.x - b->at.x) / std::max(1.0, far) * 7, a.at.y + (a.at.y - b->at.y) / std::max(1.0, far) * 7,
                    a.at.level};
            if (g.nearestFree(to, 5))
                go(a, to, true);
            else
                stay(a), a.crouched = true;
        }
        break;
    case Intent::Engage: {
        const bool flanked = a.covered && !a.going && !a.out && g.exposure(b->at, a.at, true) > 0.3;
        const bool restless = a.covered && !a.going && e.rng.chance(0.03 + 0.05 * a.courage);
        if (b->armed > 0.5 || a.force == Force::Lethal) {
            if (!a.covered || flanked || restless || !a.hasPeek) {
                if (!toShelter(a, b->at, restless ? 24 : 16, true) && !a.covered) {
                    // In the open one keeps moving across the line rather than along it.
                    if (!a.going && far > 5) {
                        const double c = std::atan2(b->at.y - a.at.y, b->at.x - a.at.x) + (e.rng.chance(0.5) ? 1.3 : -1.3);
                        Spot to{a.at.x + std::cos(c) * 3, a.at.y + std::sin(c) * 3, a.at.level};
                        if (g.nearestFree(to, 1.5) && g.walkable(a.at, to)) go(a, to, false);
                    }
                }
            }
        } else if (far > 5 && b->sees) { // towards somebody with empty hands, not to within reach
            const double k = (far - 4) / far;
            Spot to{a.at.x + (b->at.x - a.at.x) * k, a.at.y + (b->at.y - a.at.y) * k, b->at.level};
            if (g.nearestFree(to, 3)) go(a, to, far > 14);
        } else {
            stay(a);
        }
        break;
    }
    case Intent::Pursue: {
        Spot to = b->at;
        if (far < 2.5)
            stay(a); // not here any more
        else if (g.nearestFree(to, 4))
            go(a, to, far > 9 && a.stamina > 0.3);
        break;
    }
    case Intent::Disengage:
    case Intent::Withdraw: {
        const Spot to = nearestWay(a, b ? &b->at : nullptr);
        if (a.side == Side::Officers || best == Intent::Disengage) { // out of reach, not out of the city
            if (!b || far > 38)
                stay(a);
            else
                go(a, to, true);
        } else {
            go(a, to, b != nullptr);
        }
        break;
    }
    case Intent::Aid:
    case Intent::Apprehend: {
        a.target = best == Intent::Aid ? help : take;
        if (a.target < 0) break;
        Spot to = who(a.target).at;
        for (const Belief& c : a.beliefs)
            if (c.who == a.target) to = c.at;
        const double d = distance(a.at, to);
        if (d < 0.95) {
            stay(a);
            for (Belief& c : a.beliefs) // nobody here: it was somewhere else
                if (c.who == a.target && !c.sees && distance(a, who(a.target)) > 1.5)
                    c.down = c.yields = false, c.seen = -9999, a.think = e.tick + 5;
        } else {
            // To arm's length on the near side, or any other side that is free.
            const double c = std::atan2(a.at.y - to.y, a.at.x - to.x);
            for (const double turn : {0.0, 0.8, -0.8, 1.6, -1.6, 2.4, -2.4, 3.14}) {
                const Spot p{to.x + std::cos(c + turn) * 0.8, to.y + std::sin(c + turn) * 0.8, to.level};
                if (!g.clear(p, kBody + 0.02) || !free(a, p) || !g.walkable(to, p)) continue;
                go(a, p, d > 6 && best == Intent::Aid);
                break;
            }
        }
        break;
    }
    case Intent::Search: {
        const Group& s = *mine;
        // Each looks into another place: the nearest that nobody has seen and nobody else is on the way to.
        int pick = -1;
        double least = 1e9;
        for (size_t i = 0; i < g.places.size(); ++i) {
            if (std::find(s.searched.begin(), s.searched.end(), static_cast<int>(i)) != s.searched.end()) continue;
            const Spot& p = g.places[i].at;
            double d = distance(a.at, p) + 0.8 * distance(s.goal, p);
            for (const Actor& o : e.actors)
                if (o.id != a.id && fit(o) && o.side == a.side && o.going && distance(o.goal, p) < 2) d += 60;
            if (d < least) least = d, pick = static_cast<int>(i);
        }
        if (pick >= 0)
            go(a, g.places[static_cast<size_t>(pick)].at, false);
        else
            stay(a);
        break;
    }
    case Intent::Move:
    case Intent::Regroup: {
        Spot to;
        if (mine->leader == a.id) {
            to = mine->goal;
            if (mine->task == Task::Regroup)
                stay(a);
            else if (distance(a.at, to) > 1.2 && g.nearestFree(to, 4))
                go(a, to, distance(a.at, to) > 30 && a.stamina > 0.5);
        } else if (place(a, *mine, to)) {
            const double d = distance(a.at, to);
            if (d > 0.7) go(a, to, d > 6);
        }
        break;
    }
    case Intent::Communicate:
        tell(a, a.side == Side::Officers);
        break;
    case Intent::Escort: {
        a.target = -1;
        const Spot to = nearestWay(a, nullptr);
        bool waits = false, passage = false;
        for (const Actor& o : e.actors)
            waits = waits || (o.restrained && !o.gone && !o.down && o.holder == a.id && distance(o, a) > 4);
        for (const Spot& d : g.doors) passage = passage || distance(d, a.at) < 1.6;
        if (under || e.resolvedAt == 0 || (waits && !passage))
            stay(a);
        else if (distance(a.at, to) > 1.5)
            go(a, to, false);
        break;
    }
    default:
        if (changed && !a.covered) stay(a);
        break;
    }
    // Words, as long as there is somebody to hear them.
    if (a.side == Side::Officers && b && b->sees && far < 30 &&
        (a.force == Force::Verbal || (risk < 0.75 && e.tick - e.shotAt > 40)) && e.tick - a.talkUntil > 15 &&
        e.rng.chance(0.4 + 0.4 * a.tact)) {
        a.talkUntil = e.tick + 16;
        if (a.force == Force::Verbal) record(a, who(b->who), Force::Verbal);
        cue(CueKind::Call, a, b->who);
        Actor& t = who(b->who);
        e.called = true;
        if (active(t)) {
            const double push =
                e.rng.range(0.03, 0.12) * (0.5 + a.tact) * (1.3 - t.aggression) * (near > 0 ? 1 + 0.12 * mates : 1);
            t.resolve = std::max(0.0, t.resolve - push);
        }
    }
    // What they do about it may be something other than force or words.
    if (a.force == Force::None || a.force == Force::Verbal) {
        if (a.intent == Intent::Withdraw || a.intent == Intent::Disengage) a.force = Force::Disengage;
        if (a.intent == Intent::Aid) a.force = Force::Medical;
        if (a.intent == Intent::Apprehend) a.force = Force::Physical;
    }
}

void Engine::follow(Actor& a) {
    if (!fit(a) || a.yielded || a.stair >= 0) return;
    if (a.covered && distance(a.at, a.goal) < 0.3 && !a.going) {
        const bool fighting = a.intent == Intent::Engage && a.force == Force::Lethal;
        if (e.tick >= a.peekUntil) {
            const bool out = !a.out && a.hasPeek && fighting && a.reloadUntil == 0 && a.loaded > 0;
            const int low = out ? 14 : 7, high = out ? 30 : 24;
            const int wait = e.rng.between(low, high);
            a.peekUntil = e.tick + wait + (out ? 0 : static_cast<int>(10 * a.stress));
            a.out = out;
        }
        if (a.reloadUntil > 0 || e.tick - a.hurtAt < 12) a.out = false;
        a.crouched = !a.out;
    }
    if (a.covered && a.hasPeek && !a.going) { // half a step out, half a step back
        const Spot& to = a.out ? a.peek : a.goal;
        const double d = distance(a.at, to);
        if (d > 0.12 && d < 2) {
            const double k = std::min(1.0, 0.16 / d);
            const Spot n{a.at.x + (to.x - a.at.x) * k, a.at.y + (to.y - a.at.y) * k, a.at.level};
            if (g.clear(n, kBody) && free(a, n)) a.at = n;
        }
        if (!a.out && d < 0.3 && e.tick >= a.peekUntil) a.crouched = true;
    }
    if (a.intent == Intent::Search && a.going) { // seen from the door is seen
        Group* s = groupOf(a);
        for (size_t i = 0; s && i < g.places.size(); ++i)
            if (distance(a.at, g.places[i].at) < 1.3 &&
                std::find(s->searched.begin(), s->searched.end(), static_cast<int>(i)) == s->searched.end()) {
                s->searched.push_back(static_cast<int>(i));
                stay(a);
                a.think = std::min(a.think, e.tick + 8);
            }
    }
    // The formation moves on while they walk.
    if ((a.intent == Intent::Move || a.intent == Intent::Regroup) && (e.tick + a.id) % 5 == 0 && a.group >= 0) {
        const Group& s = e.groups[static_cast<size_t>(a.group)];
        Spot to;
        if (s.leader != a.id && place(a, s, to)) {
            const double d = distance(a.at, to);
            if (d > 0.7 && distance(a.goal, to) > 0.5) {
                const bool run = d > 5 || (a.running && d > 2.5);
                go(a, to, run);
            }
        } else if (s.leader == a.id && a.going) { // the one in front does not run away from the others
            double behind = 0;
            for (const Actor& o : e.actors)
                if (o.group == a.group && active(o) && o.intent == Intent::Move) behind = std::max(behind, distance(a, o));
            a.running = a.running && behind < 7;
        }
    }
}

} // namespace metro::combat
