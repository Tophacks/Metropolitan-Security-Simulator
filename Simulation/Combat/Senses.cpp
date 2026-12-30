// SPDX-License-Identifier: Apache-2.0
// What each person notices, takes for true and tells others. Nobody acts on the state of somebody else directly, only on this.
#include "Combat/Engine.h"

#include <algorithm>
#include <cmath>

namespace metro::combat {

Belief& Engine::belief(Actor& a, int other) {
    for (Belief& b : a.beliefs)
        if (b.who == other) return b;
    Belief b;
    b.who = other;
    b.hostile = who(other).side == a.side ? 0 : 0.2;
    a.beliefs.push_back(b);
    return a.beliefs.back();
}

void Engine::look(Actor& a) {
    if (a.down || a.gone) return;
    const double nerves = std::clamp(a.stress, 0.0, 1.0);
    for (const Actor& o : e.actors) {
        if (o.id == a.id || o.gone) continue;
        const double far = distance(a, o);
        const double off = std::abs(wrap(std::atan2(o.at.y - a.at.y, o.at.x - a.at.x) - a.heading));
        const double shown = far < 75 && (off < 1.75 || far < 4) ? exposed(a, o) : 0;
        const bool firing = e.tick - o.firedAt < 4;
        Belief& b = belief(a, o.id);
        b.sees = shown > 0.15 || (shown > 0 && firing);
        if (!b.sees) {
            if (firing && far < 90) { // heard, and only roughly known where
                const double ex = e.rng.normal(0, 1.5 + far * 0.06), ey = e.rng.normal(0, 1.5 + far * 0.06);
                if (e.tick - b.seen > 15) b.at = {o.at.x + ex, o.at.y + ey, o.at.level};
                b.seen = std::max(b.seen, e.tick - 10);
                b.armed = std::max(b.armed, 0.8), b.sure = std::max(b.sure, 0.45);
                if (o.side != a.side) b.hostile = std::max(b.hostile, 0.85);
            }
            continue;
        }
        b.at = o.at, b.seen = e.tick, b.sure = std::min(1.0, b.sure + 0.35);
        // Giving up and falling are not always understood at once.
        const double grasp = 0.25 + 0.5 * a.judgement - 0.25 * nerves;
        const bool harmless = o.yielded || o.restrained;
        if (b.yields != harmless && e.rng.chance(grasp)) b.yields = harmless;
        if (b.down != o.down && e.rng.chance(grasp + 0.2)) b.down = o.down;
        if (o.side == a.side) continue;
        const bool held = o.drawn != Tool::None;
        const double clear = 0.5 / (1 + far / 25);
        b.armed += ((o.drawn == Tool::Lethal ? 1.0 : held ? 0.5 : 0.1) - b.armed) * clear;
        const bool aims = o.raised > 0.6 && std::abs(wrap(std::atan2(a.at.y - o.at.y, a.at.x - o.at.x) - o.heading)) < 0.4;
        double means = 0.2;
        if (firing)
            means = 1;
        else if (aims && held)
            means = 0.85;
        else if (b.yields || b.down)
            means = 0.02;
        else if (o.intent == Intent::Engage && held)
            means = 0.6;
        const bool leaves = !aims && std::hypot(o.vx, o.vy) > 2 && off < 1.75;
        b.hostile += (means - b.hostile) * (means > b.hostile ? 0.4 : leaves ? 0.12 : 0.05);
        // A hand that comes up, a thing that shines: under strain some see what is not there.
        if (a.side == Side::Officers && o.side == Side::Opponents && !b.yields && !b.down &&
            e.rng.chance(0.0035 * (1.1 - a.judgement) * (0.4 + 2 * nerves)))
            b.armed = std::max(b.armed, 0.9), b.hostile = std::max(b.hostile, 0.95);
    }
}

void Engine::tell(Actor& a, bool radio) {
    a.talkUntil = e.tick + 14;
    cue(CueKind::Report, a);
    const std::vector<Belief> known = a.beliefs;
    for (Actor& o : e.actors) {
        if (o.id == a.id || o.side != a.side || !fit(o)) continue;
        if (!radio && distance(a, o) > 25) continue;
        for (const Belief& b : known) {
            if (who(b.who).side == a.side && !b.down) continue;
            if (b.who == o.id) continue;
            Belief& c = belief(o, b.who);
            if (c.sees || c.seen >= b.seen) continue;
            c.at = b.at, c.seen = b.seen, c.yields = b.yields, c.down = b.down;
            c.sure = std::max(c.sure, b.sure * 0.8);
            c.armed = std::max(c.armed, b.armed * 0.85), c.hostile = std::max(c.hostile, b.hostile * 0.8);
        }
    }
}

/// How dangerous they take somebody to be, 0..1. That somebody is armed does not make them dangerous: what they seem to intend
/// does.
double Engine::danger(const Actor& a, const Belief& b) const {
    if (b.yields || b.down || b.who < 0) return 0;
    const double age = static_cast<double>(e.tick - b.seen) / kTicks;
    const double fresh = b.sees ? 1 : std::max(0.0, 0.9 - age / 25);
    const double fear = (a.stress - 0.4) * 0.3 * (1 - a.judgement);
    return std::clamp(b.hostile * (0.3 + 0.7 * b.armed) * fresh + (b.hostile > 0.5 ? fear : 0), 0.0, 1.0);
}

const Belief* Engine::foe(const Actor& a) const {
    const Belief* best = nullptr;
    double most = 0;
    for (const Belief& b : a.beliefs) {
        const Actor& o = who(b.who);
        if (o.side == a.side || (a.side == Side::Officers && o.side == Side::Bystanders) || b.yields || b.down) continue;
        if (a.side == Side::Opponents && o.side == Side::Bystanders) continue;
        const double age = static_cast<double>(e.tick - b.seen) / kTicks;
        if (age > 40) continue;
        const double v = 0.15 + danger(a, b) + (b.sees ? 0.5 : 0) + (b.who == a.target ? 0.15 : 0) +
                         0.4 / (1 + distance(a.at, b.at) / 12) - age * 0.015;
        if (v > most) most = v, best = &b;
    }
    return best;
}

bool Engine::threatened(const Actor& a) const {
    if (e.tick - a.hurtAt < 40) return true;
    for (const Belief& b : a.beliefs)
        if (who(b.who).side != a.side && danger(a, b) > 0.5) return true;
    return false;
}

} // namespace metro::combat
