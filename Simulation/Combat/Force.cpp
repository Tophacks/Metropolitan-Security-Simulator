// SPDX-License-Identifier: Apache-2.0
// Equipment and force. All figures are invented for the game: a use has a chance to have an effect, and an effect costs health,
// composure and resolve. Every use is written down with what the one who used it believed.
#include "Combat/Engine.h"

#include <algorithm>
#include <cmath>

namespace metro::combat {

namespace {
constexpr int kMagazine = 12, kReload = 26, kSwitch = 9;
constexpr double kDeviceRange = 7, kReachOut = 1.15;
} // namespace

ForceRecord& Engine::record(const Actor& a, const Actor& t, Force level) {
    const Belief* b = nullptr;
    for (const Belief& c : a.beliefs)
        if (c.who == t.id) b = &c;
    const bool real = !t.yielded && !t.down && t.drawn == Tool::Lethal && (t.intent == Intent::Engage || e.tick - t.firedAt < 50);
    for (ForceRecord& r : e.records)
        if (r.who == a.id && r.target == t.id && r.level == level && e.tick - r.last < 150) {
            r.last = e.tick, ++r.uses;
            if (level == Force::Lethal && !real) r.disproportionate = true;
            return r;
        }
    ForceRecord r;
    r.t = r.last = e.tick, r.who = a.id, r.target = t.id, r.level = level, r.uses = 1;
    r.believed = b ? danger(a, *b) : 0, r.armed = b ? b->armed : 0;
    r.distance = distance(a, t), r.stress = a.stress, r.real = real;
    r.disproportionate = (level == Force::Lethal && !real) || (level >= Force::Physical && level <= Force::Lethal && t.yielded);
    e.records.push_back(std::move(r));
    return e.records.back();
}

void Engine::strike(Actor& a, Actor& t, double harm) {
    harm *= 1 - 0.6 * t.protection;
    t.health = std::max(0.0, t.health - harm);
    t.bleeding = std::min(0.012, t.bleeding + harm * 0.012);
    t.stress = std::min(1.0, t.stress + 0.3), t.resolve = std::max(0.0, t.resolve - 0.2 - harm * 0.4);
    t.hurtAt = e.tick, t.reelUntil = e.tick + 9, t.think = std::min(t.think, e.tick + 10), t.aided = false;
    t.reloadUntil = 0, t.out = false;
    cue(CueKind::Hit, a, t.id, true);
    for (Actor& o : e.actors) // those who see it
        if (o.side == t.side && o.id != t.id && fit(o) && distance(o, t) < 25)
            o.stress = std::min(1.0, o.stress + 0.1), o.resolve -= 0.04;
    if (t.health > 0.3 && !(t.health < 0.5 && e.rng.chance(0.3))) return;
    t.down = true, t.going = false, t.path.clear(), t.raised = 0, t.drawn = t.wanted = Tool::None;
    cue(CueKind::Fall, t);
}

void Engine::shoot(Actor& a, Actor& t) {
    const double far = distance(a, t), shown = exposed(a, t);
    --a.loaded, ++a.fired, ++e.shots;
    a.firedAt = e.shotAt = e.tick;
    const int wait = e.rng.between(7, 16);
    a.nextShot = e.tick + wait;
    ForceRecord& r = record(a, t, Force::Lethal);
    const size_t index = static_cast<size_t>(&r - e.records.data());
    const double sway = std::hypot(a.vx, a.vy), pace = std::hypot(t.vx, t.vy);
    const double chance = (0.05 + 0.25 * a.skill) * shown / (1 + far / 28) * (1 - 0.45 * a.stress) *
                          (1 - 0.1 * std::min(4.0, pace)) * (1 - 0.25 * std::min(2.0, sway));
    const bool hit = e.rng.chance(chance);
    Actor* struck = hit ? &t : nullptr;
    if (!hit) // it goes somewhere: whoever stands close to the line may be the one
        for (Actor& o : e.actors) {
            if (o.id == a.id || o.id == t.id || o.gone || o.down || o.at.level != a.at.level) continue;
            const double c = std::cos(a.heading), s = std::sin(a.heading);
            const double along = (o.at.x - a.at.x) * c + (o.at.y - a.at.y) * s,
                         off = std::abs((o.at.y - a.at.y) * c - (o.at.x - a.at.x) * s);
            if (along < 1 || along > 45 || off > 0.5 || exposed(a, o) < 0.3) continue;
            if (e.rng.chance(0.08)) {
                struck = &o;
                break;
            }
        }
    Cue c;
    c.t = e.tick, c.kind = CueKind::Fire, c.who = a.id, c.target = t.id, c.effect = struck != nullptr;
    c.x = a.at.x, c.y = a.at.y, c.z = g.z(a);
    const double wild = struck ? 0.05 : 0.9, wx = e.rng.normal(0, wild), wy = e.rng.normal(0, wild);
    const Actor& end = struck ? *struck : t;
    c.tx = end.at.x + wx, c.ty = end.at.y + wy, c.tz = g.z(end);
    e.cues.push_back(c);
    // Being fired at wears people down whether or not it hits.
    for (Actor& o : e.actors)
        if (o.side != a.side && fit(o) && o.at.level == t.at.level && std::hypot(o.at.x - t.at.x, o.at.y - t.at.y) < 4) {
            o.stress = std::min(1.0, o.stress + 0.035 * (1.3 - o.courage)), o.resolve -= 0.012 * (1.3 - o.courage);
            if (o.think > e.tick + 4 && !o.covered) o.think = e.tick + 4;
        }
    a.stress = std::min(1.0, a.stress + 0.01);
    if (!struck) return;
    const double harm = e.rng.range(0.14, 0.42);
    ++a.hits;
    if (struck != &t) { // somebody else than was meant
        ForceRecord& other = record(a, *struck, Force::Lethal);
        ++other.hits, other.harm += harm, other.disproportionate = true, other.outcome = "struck in place of another";
    } else {
        ++e.records[index].hits, e.records[index].harm += harm;
    }
    strike(a, *struck, harm);
}

void Engine::discharge(Actor& a, Actor& t) {
    --a.charges;
    a.nextShot = e.tick + 30;
    const bool hit = e.rng.chance((0.45 + 0.35 * a.skill) * exposed(a, t));
    ForceRecord& r = record(a, t, Force::LessLethal);
    cue(CueKind::Device, a, t.id, hit);
    if (!hit) return;
    ++r.hits, r.harm += 0.04;
    t.health = std::max(0.31, t.health - 0.04);
    t.stunUntil = e.tick + 35, t.resolve = std::max(0.0, t.resolve - 0.35), t.stress = std::min(1.0, t.stress + 0.25);
    t.going = false, t.raised = 0, t.hurtAt = e.tick;
    r.outcome = "took effect";
}

void Engine::grapple(Actor& a, Actor& t) {
    a.nextShot = e.tick + 10;
    if (!t.yielded) {
        record(a, t, Force::Physical);
        cue(CueKind::Grapple, a, t.id);
        t.reelUntil = std::max(t.reelUntil, e.tick + 5); // held on to
        double chance = 0.22 + 0.3 * a.skill - 0.22 * t.stamina * t.health + (e.tick < t.stunUntil ? 0.5 : 0);
        for (const Actor& o : e.actors)
            if (o.id != a.id && o.side == a.side && fit(o) && o.target == t.id && distance(o, t) < 1.6) chance += 0.2;
        t.stamina = std::max(0.0, t.stamina - 0.08), a.stamina = std::max(0.0, a.stamina - 0.05);
        if (!e.rng.chance(chance)) {
            if (e.rng.chance(0.25 * t.aggression)) { // struck
                a.health = std::max(0.35, a.health - 0.05), a.reelUntil = e.tick + 6, a.hurtAt = e.tick;
                cue(CueKind::Hit, t, a.id, true);
            }
            return;
        }
        for (ForceRecord& r : e.records)
            if (r.who == a.id && r.target == t.id && r.level == Force::Physical) r.outcome = "restrained";
    } else { // it takes a moment, during which both stand still
        if (a.workOn != t.id) a.workOn = t.id, a.workUntil = e.tick + 25;
        if (e.tick < a.workUntil) {
            a.nextShot = e.tick + 2;
            return;
        }
        a.workOn = -1;
    }
    t.restrained = true, t.holder = a.id, t.going = false, t.path.clear(), t.drawn = t.wanted = Tool::None, t.raised = 0;
    t.firearm = t.device = false, t.crouched = false, t.target = -1;
    if (a.wanted != Tool::None) a.wanted = Tool::None;
    cue(CueKind::Restrained, a, t.id);
}

void Engine::care(Actor& a, Actor& t) {
    if (a.workOn != t.id) { // begins
        a.workOn = t.id, a.workUntil = e.tick + 70;
        cue(CueKind::Aid, a, t.id);
        record(a, t, Force::Medical).outcome = "aid given";
    }
    if (e.tick < a.workUntil) return;
    a.workOn = -1, a.think = e.tick;
    t.bleeding = 0, t.aided = true;
    t.health = std::max(t.health, 0.05);
}

void Engine::handle(Actor& a) {
    if (!fit(a) || a.yielded || e.tick < a.reelUntil || e.tick < a.stunUntil) {
        a.raised = std::max(0.0, a.raised - 0.2);
        return;
    }
    // Change what is in the hand.
    if (a.switchUntil > 0 && e.tick >= a.switchUntil) {
        a.switchUntil = 0;
        a.drawn = a.wanted;
    }
    if (a.drawn != a.wanted && a.switchUntil == 0 && a.reloadUntil == 0) {
        cue(a.wanted == Tool::None ? CueKind::Holster : CueKind::Draw, a, -1, false, static_cast<int>(a.wanted));
        a.switchUntil = e.tick + kSwitch;
    }
    // Reload.
    if (a.reloadUntil > 0 && e.tick >= a.reloadUntil) a.reloadUntil = 0, a.loaded = kMagazine, --a.spare;
    if (a.drawn == Tool::Lethal && a.reloadUntil == 0 && a.switchUntil == 0 && a.spare > 0 &&
        (a.loaded == 0 || (a.loaded < 4 && a.covered && !a.out))) {
        a.reloadUntil = e.tick + kReload;
        cue(CueKind::Reload, a);
    }
    const bool ready = a.drawn != Tool::None && a.switchUntil == 0 && a.reloadUntil == 0;
    const bool means = a.force == Force::Lethal || a.force == Force::LessLethal;
    const Belief* b = nullptr;
    for (const Belief& c : a.beliefs)
        if (c.who == a.target) b = &c;
    const bool aim = ready && means && b && (b->sees || (a.out && e.tick - b->seen < 30)) && !(a.covered && a.hasPeek && !a.out);
    a.raised = std::clamp(a.raised + (aim ? 0.22 : -0.16), 0.0, 1.0);
    if (a.target < 0 || !b) return;
    Actor& t = who(a.target);
    if (t.gone) return;
    const double far = distance(a, t);
    if (a.intent == Intent::Apprehend && !t.restrained && !t.down && far < kReachOut && t.stair < 0 && a.stair < 0) {
        if (e.tick >= a.nextShot) grapple(a, t);
        return;
    }
    if (a.intent == Intent::Aid && t.down && !t.aided && far < 1.3) {
        care(a, t);
        return;
    }
    if (!aim || a.raised < 0.95 || e.tick < a.nextShot || !b->sees || b->down || b->yields || t.down) return;
    if (std::abs(wrap(std::atan2(t.at.y - a.at.y, t.at.x - a.at.x) - a.heading)) > 0.12) return;
    if (exposed(a, t) <= 0) return;
    if (a.drawn == Tool::LessLethal) {
        if (a.force == Force::LessLethal && a.charges > 0 && far < kDeviceRange) discharge(a, t);
        return;
    }
    if (a.force != Force::Lethal || a.loaded <= 0) return;
    if (a.side == Side::Officers && danger(a, *b) <= line(a)) { // not any more: what they decided a moment ago is no reason
        judge(a);
        return;
    }
    // Not past a colleague, for those who notice one there.
    const double c = std::cos(a.heading), s = std::sin(a.heading);
    for (const Actor& o : e.actors) {
        if (o.id == a.id || o.id == t.id || o.gone || o.at.level != a.at.level) continue;
        if (o.side != a.side && !(a.side == Side::Officers && o.side == Side::Bystanders)) continue;
        const double along = (o.at.x - a.at.x) * c + (o.at.y - a.at.y) * s,
                     off = std::abs((o.at.y - a.at.y) * c - (o.at.x - a.at.x) * s);
        if (along > 0 && along < far + 3 && off < 0.75) {
            if (e.rng.chance(0.97)) {
                a.nextShot = e.tick + 3;
                return;
            }
        }
    }
    shoot(a, t);
}

} // namespace metro::combat
