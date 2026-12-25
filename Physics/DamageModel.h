// SPDX-License-Identifier: Apache-2.0
// Gameplay damage model. Severity is an abstract 0..1 scale tuned for play; it does not describe real weapons or structures.
#pragma once

namespace metro::physics {

struct Toughness {
    double threshold; ///< impulse per unit size that leaves no mark
    double capacity;  ///< additional impulse that destroys the object
};
constexpr Toughness kVehicleBody{2.0, 26.0}; ///< closing speed in m/s
constexpr Toughness kStreetProp{1.5, 9.0};
constexpr Toughness kWindow{0.8, 2.5};
constexpr Toughness kFacade{6.0, 60.0};

/// Severity left by an impact, from 0 (nothing) to 1 (destroyed).
constexpr double severity(const Toughness& t, double impulse) {
    const double s = (impulse - t.threshold) / t.capacity;
    return s < 0 ? 0 : s > 1 ? 1 : s;
}

/// Repeated damage accumulates with diminishing effect and never exceeds 1.
constexpr double combine(double a, double b) { return a + b - a * b; }

/// Permanent deformation depth in metres for a vehicle panel. Used by the visual layer.
constexpr double panelDent(double sev) { return 0.45 * sev * sev + 0.05 * sev; }

} // namespace metro::physics
