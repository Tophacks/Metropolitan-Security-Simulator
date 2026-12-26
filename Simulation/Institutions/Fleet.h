// SPDX-License-Identifier: Apache-2.0
// Fixed facts about each class of agency vehicle.
#pragma once
#include "World/Enums.h"

namespace metro {

constexpr int crewSize(VehicleKind k) {
    switch (k) {
    case VehicleKind::FireEngine:
    case VehicleKind::ArmouredResponse:
    case VehicleKind::CutterVessel:
        return 4;
    case VehicleKind::PatrolCar:
    case VehicleKind::Suv:
    case VehicleKind::UnmarkedCar:
        return 1;
    default:
        return 2;
    }
}
constexpr bool isVessel(VehicleKind k) {
    return k == VehicleKind::PatrolBoat || k == VehicleKind::CutterVessel || k == VehicleKind::CargoVessel;
}
constexpr bool isPrivate(VehicleKind k) { return k >= VehicleKind::Sedan && k <= VehicleKind::PrivateSuv; }
/// Length in metres, which is what a vehicle takes up in a queue or at the kerb.
constexpr double vehicleLength(VehicleKind k) {
    switch (k) {
    case VehicleKind::FireEngine:
        return 9.2;
    case VehicleKind::CityBus:
        return 12;
    case VehicleKind::RecoveryTruck:
        return 8;
    case VehicleKind::ArmouredResponse:
    case VehicleKind::Ambulance:
    case VehicleKind::DeliveryVan:
        return 6.5;
    default:
        return 4.7;
    }
}
/// Approximate upright body width used for road-clearance queries (not a mesh).
constexpr double vehicleWidth(VehicleKind k) {
    switch (k) {
    case VehicleKind::FireEngine:
    case VehicleKind::CityBus:
    case VehicleKind::RecoveryTruck:
    case VehicleKind::ArmouredResponse:
        return 2.6;
    case VehicleKind::Ambulance:
    case VehicleKind::DeliveryVan:
        return 2.2;
    default:
        return 1.9;
    }
}
constexpr bool patrols(VehicleKind k) {
    return k == VehicleKind::PatrolCar || k == VehicleKind::Suv || k == VehicleKind::UnmarkedCar ||
           k == VehicleKind::PatrolBoat || k == VehicleKind::CutterVessel;
}
constexpr double vehiclePrice(VehicleKind k) {
    constexpr double price[] = {68000, 82000, 52000, 420000, 240000, 780000, 310000, 2600000,
                                26000, 21000, 38000, 45000,  390000, 160000, 9000000};
    return price[static_cast<int>(k)];
}
/// Whether a vehicle of this class can deliver a capability. The agency must hold the capability as well.
constexpr bool provides(VehicleKind k, Capability c) {
    switch (k) {
    case VehicleKind::PatrolCar:
        return c == Capability::Patrol || c == Capability::Corrections || c == Capability::Protective || c == Capability::Border;
    case VehicleKind::Suv:
        return c == Capability::Patrol || c == Capability::Protective || c == Capability::Border || c == Capability::Corrections;
    case VehicleKind::UnmarkedCar:
        return c == Capability::Investigation || c == Capability::Intelligence || c == Capability::Protective;
    case VehicleKind::ArmouredResponse:
        return c == Capability::Tactical;
    case VehicleKind::Ambulance:
        return c == Capability::Medical;
    case VehicleKind::FireEngine:
        return c == Capability::Fire;
    case VehicleKind::PatrolBoat:
    case VehicleKind::CutterVessel:
        return c == Capability::Marine;
    default:
        return false;
    }
}

} // namespace metro
