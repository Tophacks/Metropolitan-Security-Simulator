// SPDX-License-Identifier: Apache-2.0
#include "Combat/Engine.h"

#include <algorithm>
#include <cmath>

namespace metro::combat {

double Engine::exposed(const Actor& from, const Actor& to) const {
    if (from.stair >= 0 || to.stair >= 0) { // on the steps one is seen by those on the same steps and at their ends
        const double d = std::hypot(from.at.x - to.at.x, from.at.y - to.at.y);
        if (from.stair >= 0 && to.stair >= 0) return d < 6 ? 0.6 : 0;
        const Stair& s = g.stairs[static_cast<size_t>(std::max(from.stair, to.stair))];
        const Actor& other = from.stair >= 0 ? to : from;
        return other.at.level != s.from && other.at.level != s.to ? 0 : d < 5 ? 0.6 : 0;
    }
    return g.exposure(from.at, to.at, to.crouched || to.down);
}

void Engine::cue(CueKind kind, const Actor& a, int target, bool effect, int note) {
    Cue c;
    c.t = e.tick, c.kind = kind, c.who = a.id, c.target = target, c.effect = effect, c.note = note;
    c.x = a.at.x, c.y = a.at.y, c.z = g.z(a);
    if (target >= 0) {
        const Actor& t = who(target);
        c.tx = t.at.x, c.ty = t.at.y, c.tz = g.z(t);
    }
    e.cues.push_back(c);
}

int Engine::join(Actor a) {
    if (!g.nearestFree(a.at, 8)) return -1;
    a.id = static_cast<int>(e.actors.size());
    const Spot around = a.at;
    bool ok = false;
    for (int ring = 0; ring < 12 && !ok; ++ring)
        for (int k = 0; k < (ring ? 8 : 1) && !ok; ++k) {
            Spot p{around.x + std::cos(k * 0.785 + ring) * ring * 0.7, around.y + std::sin(k * 0.785 + ring) * ring * 0.7,
                   around.level};
            if (!g.reachable(p) || !g.clear(p, Ground::kClear)) continue;
            ok = std::none_of(e.actors.begin(), e.actors.end(), [&](const Actor& o) {
                return !o.gone && o.at.level == p.level && std::hypot(o.at.x - p.x, o.at.y - p.y) < 2.2 * kBody;
            });
            if (ok) a.at = p;
        }
    if (!ok) return -1;
    a.goal = a.at;
    a.think = e.tick + a.id % 10;
    a.trail.clear();
    e.actors.push_back(std::move(a));
    show(e.actors.back());
    return e.actors.back().id;
}

void Engine::form(Side side) {
    if (side == Side::Bystanders) return; // they belong to nobody
    for (Actor& a : e.actors) {
        if (a.side != side || a.group >= 0 || !active(a)) continue;
        int best = -1;
        double least = 25;
        for (size_t i = 0; i < e.groups.size(); ++i) {
            if (e.groups[i].side != side || e.groups[i].leader < 0) continue;
            int n = 0;
            for (const Actor& o : e.actors) n += o.group == static_cast<int>(i) && active(o);
            const double d = distance(a, who(e.groups[i].leader));
            if (n < 5 && d < least) least = d, best = static_cast<int>(i);
        }
        if (best < 0) {
            Group b;
            b.side = side, b.leader = a.id, b.goal = {e.x, e.y, 0};
            best = static_cast<int>(e.groups.size());
            e.groups.push_back(std::move(b));
        } else if (Group& b = e.groups[static_cast<size_t>(best)]; a.rank > who(b.leader).rank) {
            b.leader = a.id;
        } else {
            a.hearAt = e.tick + 5; // is told what it is about
        }
        a.group = best;
    }
}

void Engine::condition(Actor& a) {
    if (a.gone) return;
    if (a.bleeding > 0 && !a.aided) {
        a.health = std::max(0.02, a.health - a.bleeding * kStep);
        if (!a.down && a.health < 0.22) {
            a.down = true, a.raised = 0, a.drawn = a.wanted = Tool::None;
            stay(a);
            cue(CueKind::Fall, a);
        }
    }
    const bool calm = e.tick - a.hurtAt > 50 && e.tick - e.shotAt > 30;
    a.stress = std::clamp(a.stress + (calm ? -0.012 : -0.002) * kStep * (0.6 + a.courage), 0.0, 1.0);
    a.resolve = std::clamp(a.resolve, 0.0, 1.0);
    if (e.tick > 2400) a.resolve = std::max(0.0, a.resolve - 0.0006 * kStep * 10);     // nobody keeps this up for ever
    if (a.holder >= 0 && (who(a.holder).down || who(a.holder).gone) && a.restrained) { // somebody else has to take over
        for (const Actor& o : e.actors)
            if (o.side == Side::Officers && fit(o) && o.id != a.holder && distance(o, a) < 6) a.holder = o.id;
    }
    if (a.hearAt > 0 && e.tick >= a.hearAt && a.group >= 0) {
        const Group& b = e.groups[static_cast<size_t>(a.group)];
        a.hearAt = 0, a.task = b.task, a.heard = b.order;
        a.think = std::min(a.think, e.tick + 3);
    }
    // Away, for those who leave.
    if (a.intent == Intent::Withdraw && a.side != Side::Officers && active(a) && a.at.level == 0)
        for (const Spot& w : e.ways)
            if (distance(a.at, w) < 2.5) {
                a.gone = true, a.going = false;
                cue(CueKind::Left, a);
                return;
            }
}

/// What can be seen of them now, in the order of what stands out most.
void Engine::show(Actor& a) {
    const double speed = std::hypot(a.vx, a.vy);
    const bool moves = speed > 0.35, runs = speed > 2.4;
    State s = moves ? (runs ? State::Run : State::Walk) : State::Idle;
    if (a.down)
        s = State::Incapacitated;
    else if (a.restrained)
        s = State::Restrained;
    else if (e.tick < a.reelUntil || e.tick < a.stunUntil)
        s = State::Injured;
    else if (a.yielded)
        s = State::Surrender;
    else if (a.reloadUntil > 0)
        s = State::Reload;
    else if (a.workOn >= 0 && a.intent == Intent::Aid)
        s = State::Aid;
    else if (a.intent == Intent::Apprehend)
        s = State::Apprehend;
    else if (a.raised > 0.5 || (a.intent == Intent::Engage && a.force == Force::Lethal && a.covered && !moves))
        s = State::Engage;
    else if (e.tick < a.talkUntil)
        s = State::Communicate;
    else if (a.intent == Intent::Escort)
        s = State::Escort;
    else if (a.going && a.covered)
        s = State::SeekShelter;
    else if (moves && a.intent == Intent::Withdraw)
        s = State::Withdraw;
    else if (moves && a.intent == Intent::Disengage)
        s = State::Disengage;
    else if (moves && a.intent == Intent::Pursue)
        s = State::Pursue;
    else if (!moves && a.crouched)
        s = State::Crouch;
    else if (!moves && a.trail.size() >= 8 && std::abs(wrap(a.heading - a.trail[a.trail.size() - 1])) > 0.2)
        s = State::Turn;
    else if (!moves && a.intent == Intent::Hold)
        s = State::Hold;
    else if (!moves && a.target >= 0)
        s = a.drawn != Tool::None ? State::Alert : State::Observe;
    else if (!moves && a.intent == Intent::Observe && a.stress > 0.3)
        s = State::Alert;
    a.state = s;
    const auto cm = [](double v) { return std::round(v * 1000) / 1000; };
    if (a.trail.size() >= 4 * kTicks) a.trail.erase(a.trail.begin(), a.trail.begin() + 4);
    for (const double v : {cm(a.at.x), cm(a.at.y), cm(g.z(a)), cm(a.heading)}) a.trail.push_back(v);
}

void Engine::finish() {
    int foes = 0, taken = 0, yielded = 0, down = 0, left = 0, officers = 0, help = 0, people = 0;
    bool seen = false;
    for (const Actor& a : e.actors) {
        if (a.side == Side::Opponents) {
            ++people;
            foes += active(a), taken += a.restrained, yielded += a.yielded && !a.restrained && !a.down, down += a.down,
                left += a.gone;
        }
        officers += a.side == Side::Officers && active(a);
        help += a.down && !a.aided && !a.gone;
        if (a.side == Side::Officers && fit(a))
            for (const Belief& b : a.beliefs) seen = seen || (b.sees && who(b.who).side == Side::Opponents && active(who(b.who)));
    }
    if (seen || e.contactAt == 0) e.contactAt = e.tick;
    const auto end = [&](Ending x) {
        e.ending = x, e.resolvedAt = e.tick;
        for (Group& b : e.groups) b.decided = std::min(b.decided, e.tick + 5);
    };
    if (e.resolvedAt == 0) {
        const int64_t since = e.tick - e.contactAt;
        if (people > 0 && foes == 0) {
            const bool words = std::any_of(e.actors.begin(), e.actors.end(),
                                           [](const Actor& a) { return a.side == Side::Opponents && a.yielded; });
            if (words)
                end(e.shots == 0 && e.called ? Ending::Negotiated : Ending::Surrender);
            else if (taken)
                end(Ending::Apprehension);
            else
                end(down >= left && down > 0 ? Ending::Incapacitation : Ending::Withdrawal);
        } else if (officers == 0 && e.reserve[0] <= 0) {
            end(Ending::Disengagement);
        } else if (since > 750 || e.tick > 9000) { // a safeguard at a quarter of an hour, for what nobody foresaw
            end(Ending::LostContact);
            for (Actor& a : e.actors)
                if (a.side == Side::Opponents && active(a)) a.gone = true, cue(CueKind::Left, a);
        }
        return;
    }
    // Afterwards: nobody is left lying or standing with their hands up.
    const int64_t after = e.tick - e.resolvedAt;
    if (after < 200) return;
    if (after < 1200 && officers > 0 && (yielded > 0 || help > 0)) return;
    if (after < 350 && taken > 0) return;
    e.over = true;
    cue(CueKind::Over, e.actors.front(), -1, false, static_cast<int>(e.ending));
    for (ForceRecord& r : e.records)
        if (r.outcome.empty()) {
            const Actor& t = who(r.target);
            r.outcome = t.restrained ? "restrained" : t.down ? "incapacitated" : t.gone ? "got away" : "no effect";
        }
}

void Engine::tick() {
    if (e.over || e.actors.empty()) return;
    ++e.tick;
    for (Actor& a : e.actors)
        if ((e.tick + a.id) % 3 == 0) look(a);
    if (e.tick % 5 == 0) {
        reinforcements();
        for (size_t i = 0; i < e.groups.size(); ++i) lead(static_cast<int>(i));
    }
    for (Actor& a : e.actors)
        if (e.tick >= a.think) think(a);
    for (Actor& a : e.actors) follow(a), handle(a);
    for (Actor& a : e.actors) move(a), condition(a);
    for (Actor& a : e.actors)
        if (!a.gone) show(a);
    if (e.tick % 5 == 0) finish();
    if (e.cues.size() > 400) e.cues.erase(e.cues.begin(), e.cues.end() - 300);
}

} // namespace metro::combat
