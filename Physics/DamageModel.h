// SPDX-License-Identifier: Apache-2.0
// Gameplay damage model. Severity is an abstract 0..1 scale tuned for play; it does not describe real weapons or structures.
#pragma once

namespace metro::physics {

/// Impulse has no real unit. It is a game quantity that only means something next to the numbers below.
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
/// The impulse that leaves a given severity: the inverse of the function above.
constexpr double impulseFor(const Toughness& t, double sev) { return t.threshold + sev * t.capacity; }

/// Repeated damage accumulates with diminishing effect and never exceeds 1.
constexpr double combine(double a, double b) { return a + b - a * b; }

/// Permanent deformation depth in metres for a vehicle panel. Used by the visual layer.
constexpr double panelDent(double sev) { return 0.45 * sev * sev + 0.05 * sev; }

/// Fictional materials. A scenario can change every number under "damage_model" (see Documentation/DESTRUCTION.md).
enum class Material : int { Glass, Masonry, Concrete, Timber, Cladding, Asphalt, Bodywork, Furniture, Count };
constexpr const char* kMaterialNames[] = {"glass",    "masonry", "concrete", "timber",
                                          "cladding", "asphalt", "bodywork", "furniture"};
struct MaterialDef {
    Toughness toughness;
    double shed;         ///< pieces of debris that a destroyed component leaves
    double flammability; ///< how far a fire reaches through it, 0..1
    double labour;       ///< multiplies the crew-days of a repair
    double tonnes;       ///< multiplies the materials of a repair
};
constexpr MaterialDef kMaterials[] = {{kWindow, 6, 0, 1, 1},        {kFacade, 7, 0.2, 1, 1},     {{8, 75}, 5, 0.1, 1.1, 1.25},
                                      {{4, 42}, 6, 1.0, 0.85, 0.6}, {{5, 50}, 4, 0.5, 0.9, 0.7}, {{6, 70}, 4, 0, 1, 1},
                                      {kVehicleBody, 3, 0.4, 1, 1}, {kStreetProp, 5, 0.3, 1, 1}};

} // namespace metro::physics
