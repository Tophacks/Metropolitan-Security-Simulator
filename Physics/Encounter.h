// SPDX-License-Identifier: Apache-2.0
// Fictional, abstract contact resolution shared by every client. The inputs are game ratings from 0 to 1; no real weapon,
// protective material or technique is described.
#pragma once

namespace metro::physics {

struct Contact {
    double threat = 0.5;     ///< how dangerous the situation is
    double control = 0.5;    ///< equipment quality times the officer's qualification
    double protection = 0.3; ///< of what the officer wears
    double fortune = 0.5;    ///< one uniform random number
};
struct ContactResult {
    double harm = 0, absorbed = 0; ///< to the officer, after protection; and what protection took
};
constexpr ContactResult resolve(const Contact& c) {
    const double raw = c.threat * (1 - 0.6 * c.control) * c.fortune * c.fortune;
    const double shield = c.protection < 0 ? 0 : c.protection > 0.92 ? 0.92 : c.protection;
    return {raw * (1 - shield), raw * shield};
}
/// Days of recovery for an injury. Care at the scene shortens it.
constexpr double recoveryDays(double harm, bool aid) { return 3 + harm * (aid ? 55 : 90); }
/// Harm from a fall, a collision or falling debris at a severity a physics client reports.
constexpr double impactHarm(int kind, double severity, double protection) {
    const double weight = kind == 1 ? 0.9 : kind == 2 ? 0.75 : 0.5;
    return weight * severity * (1 - 0.6 * (protection > 1 ? 1 : protection));
}

} // namespace metro::physics
