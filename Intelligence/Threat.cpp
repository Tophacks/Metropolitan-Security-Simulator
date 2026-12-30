// SPDX-License-Identifier: Apache-2.0
#include "Intelligence/Threat.h"

namespace metro::threat {

namespace {
constexpr double kEyesight = 60;    ///< metres beyond which nothing in a hand can be made out
constexpr double kImmediate = 0.82; ///< perceived danger below which force is no option at all
} // namespace

bool look(Impression& v, const Observer& o, const Sight& s, Rng& r) {
    const double notice = r.uniform(), reading = r.uniform(), error = r.normal(0, 1);
    if (!s.clear || s.distance > kEyesight) { // out of sight: what was seen gets old
        v.doubt = clamp01(v.doubt + 0.03);
        v.danger *= 0.97;
        v.sees = false;
        return false;
    }
    v.sees = true;
    const double acuity = clamp01(s.light * (1 - s.distance / kEyesight) * (0.45 + 0.6 * o.awareness) * (1 - 0.4 * o.fatigue));
    bool first = false;
    if (s.shown && !v.seen && notice < 0.6 * acuity) v.seen = first = true;
    if (!s.shown) v.seen = false;
    if (v.seen) {
        // Something is there. What it is becomes clear with time; nerves make an ordinary thing look worse.
        const bool weapon = s.object == Carries::Weapon;
        const double alike =
            weapon ? 0.55 + 0.42 * acuity : clamp01(0.5 - 0.45 * acuity + 0.35 * o.nerves * (1 - o.judgement) * (1 - acuity));
        const double telling = 0.52 + 0.33 * acuity;
        const double yes = v.armed * (reading < alike ? telling : 1 - telling);
        const double no = (1 - v.armed) * (reading < alike ? 1 - telling : telling);
        v.armed = std::clamp(yes / (yes + no), 0.02, 0.98);
    } else if (!s.shown) {
        v.armed = std::max(0.02, v.armed - 0.004 * acuity); // empty hands, for now
    }
    static constexpr double menace[] = {0.05, 0.15, 0.4, 0.7, 0.0, 1.0, 0.1};
    const double seems =
        clamp01(menace[idx(s.stance)] + error * (0.16 * (1 - acuity) + 0.05) + 0.1 * o.nerves * (v.seen ? 1 : 0));
    v.danger = lerp(v.danger, v.armed * seems, 0.3 + 0.4 * acuity);
    if (s.stance == Stance::Yielding) {
        if (notice < 0.35 + 0.6 * acuity) v.yields = true;
    } else {
        v.yields = false;
    }
    v.doubt = clamp01(lerp(v.doubt, 4 * v.armed * (1 - v.armed) * (1 - 0.5 * acuity), 0.35));
    return first;
}

void hear(Impression& v, const Impression& from, double trust) {
    const double share = trust * (1 - from.doubt) * (v.sees ? 0.25 : 0.6);
    v.armed = lerp(v.armed, from.armed, share);
    if (!v.sees) v.danger = lerp(v.danger, from.danger, share);
}

Choice weigh(const Impression& v, const Observer& o, const Setting& s, Rng& r) {
    Choice c;
    auto& a = c.worth;
    a.fill(-1);
    const auto worth = [&](Response k) -> double& { return a[idx(k)]; };
    const double risk = v.danger * (1 - 0.35 * o.protection) * (s.sheltered ? 0.45 : 1);
    const double others = std::min(1.0, s.bystanders / 4.0), team = std::min(1.0, s.colleagues / 3.0);
    worth(Response::Observe) = 0.36 + 0.4 * v.doubt * (1 - v.danger) - 0.5 * risk;
    worth(Response::Talk) = 0.34 + 0.45 * o.tact + 0.12 * o.kindness - 0.55 * risk - (s.speaker ? 0 : 0.45) - (v.sees ? 0 : 0.3) -
                            (v.yields ? 0.4 : 0);
    worth(Response::Shelter) = 0.02 + 0.95 * risk + 0.22 * o.nerves + 0.12 * v.armed - (s.sheltered ? 0.1 : 0);
    worth(Response::Contain) = 0.22 + 0.25 * team + 0.25 * v.armed + 0.2 * others - 0.55 * risk;
    if (!s.asked)
        worth(Response::AskHelp) =
            0.05 + 0.85 * std::max(v.armed, v.danger) + 0.25 * o.nerves - 0.2 * team - (v.yields ? 0.5 : 0);
    worth(Response::Withdraw) =
        0.02 + 0.6 * risk + 0.3 * o.nerves + 0.2 * o.fatigue - 0.45 * others - 0.25 * team - 0.35 * o.duty;
    if (s.means && !v.yields && v.sees && v.armed > 0.5 && v.danger > kImmediate)
        // Behind cover there is time, unless others are in the way of harm; and so there is when a team is coming.
        worth(Response::Defend) = 1.45 * v.danger * (s.sheltered ? 0.7 + 0.3 * others : 1) - (s.help ? 0.25 * o.judgement : 0) -
                                  0.35 * o.restraint - 0.4 * o.judgement * v.doubt - 0.15 * o.kindness + 0.15 * others - 0.1;
    if (v.yields || v.armed < 0.3)
        worth(Response::Apprehend) =
            (v.yields ? 0.95 : 0.75) - 1.2 * risk - 0.35 * v.doubt + 0.08 * team - 0.15 * (s.distance > 30);
    if (s.hurtColleague) worth(Response::Aid) = 0.85 - 0.45 * risk + 0.15 * o.kindness;
    if (s.task != Response::Count && worth(s.task) > -1) worth(s.task) += s.lead; // advice, not a remote control
    for (double& x : a)
        if (const double slip = r.normal(0, 0.03 + 0.05 * (1 - o.judgement)); x > -1) x += slip;
    int best = 0, second = -1;
    for (int k = 1; k < static_cast<int>(kResponseCount); ++k) {
        const double x = a[static_cast<size_t>(k)];
        if (x > a[static_cast<size_t>(best)])
            second = best, best = k;
        else if (second < 0 || x > a[static_cast<size_t>(second)])
            second = k;
    }
    c.response = static_cast<Response>(best);
    c.runnerUp = static_cast<Response>(second);
    return c;
}

double necessity(const Decision& d) { return clamp01(d.armed * d.danger * (1 - 0.3 * d.doubt) * 1.35); }

} // namespace metro::threat
