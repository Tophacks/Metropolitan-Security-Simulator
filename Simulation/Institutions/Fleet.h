// SPDX-License-Identifier: Apache-2.0
// Fixed facts about each class of agency vehicle.
#pragma once
#include "Physics/FlightDynamics.h"
#include "Physics/VehicleDynamics.h"
#include "World/Enums.h"

namespace metro {

constexpr int crewSize(VehicleKind k) {
    switch (k) {
    case VehicleKind::FireEngine:
    case VehicleKind::ArmouredResponse:
    case VehicleKind::CutterVessel:
    case VehicleKind::RescueTruck:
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
constexpr bool isAircraft(VehicleKind k) { return k == VehicleKind::PoliceHelicopter || k == VehicleKind::RescueHelicopter; }
constexpr bool isPrivate(VehicleKind k) { return k >= VehicleKind::Sedan && k <= VehicleKind::PrivateSuv; }
/// How each class drives and what it weighs. Everything that moves or collides reads this.
constexpr physics::VehicleSpec vehicleSpec(VehicleKind k) {
    //      mass   length width wheels centre drive brake  full  grip  turn  top  spring
    switch (k) {
    case VehicleKind::PatrolCar:
        return {1850, 4.7, 1.9, 2.95, 0.55, 3.6, 3.2, 8.6, 7.8, 5.2, 62, 1.6};
    case VehicleKind::Suv:
        return {2350, 4.7, 1.9, 2.95, 0.72, 3.1, 3.0, 8.0, 6.8, 5.6, 55, 1.4};
    case VehicleKind::FireEngine:
        return {14500, 9.2, 2.6, 5.2, 1.45, 1.2, 1.9, 5.2, 4.2, 8.2, 31, 1.0};
    case VehicleKind::CityBus:
        return {12500, 12, 2.6, 6.1, 1.25, 1.1, 1.4, 4.8, 3.8, 9.2, 25, 0.9};
    case VehicleKind::RecoveryTruck:
        return {9500, 8, 2.6, 4.6, 1.2, 1.4, 2.0, 5.6, 4.6, 7.2, 30, 1.1};
    case VehicleKind::ArmouredResponse:
        return {8200, 6.5, 2.6, 3.9, 1.25, 1.7, 2.2, 5.8, 4.8, 7.0, 34, 1.1};
    case VehicleKind::Ambulance:
        return {4400, 6.5, 2.2, 3.8, 0.95, 2.3, 2.4, 6.8, 5.6, 6.2, 42, 1.2};
    case VehicleKind::RescueTruck:
        return {11500, 8.2, 2.6, 4.6, 1.35, 1.4, 2.0, 5.4, 4.4, 7.6, 32, 1.0};
    case VehicleKind::CommandVehicle:
        return {5200, 6.5, 2.2, 3.9, 1.0, 1.9, 2.3, 6.6, 5.4, 6.4, 38, 1.2};
    case VehicleKind::ArmouredRescue:
        return {9400, 6.5, 2.6, 3.9, 1.3, 1.6, 2.2, 5.6, 4.7, 7.0, 32, 1.1};
    case VehicleKind::SupportVan:
        return {3700, 6.5, 2.2, 3.8, 0.95, 2.0, 2.4, 6.8, 5.6, 6.2, 40, 1.3};
    case VehicleKind::ForensicVan:
        return {3400, 6.5, 2.2, 3.8, 0.9, 2.0, 2.4, 6.9, 5.7, 6.2, 40, 1.3};
    case VehicleKind::DeliveryVan:
        return {3100, 6.5, 2.2, 3.8, 0.9, 2.0, 2.4, 6.9, 5.8, 6.2, 38, 1.3};
    case VehicleKind::PrivateSuv:
        return {2000, 4.7, 1.9, 2.75, 0.72, 2.7, 2.8, 7.8, 6.6, 5.5, 50, 1.4};
    case VehicleKind::Hatchback:
        return {1250, 4.7, 1.9, 2.6, 0.54, 2.7, 2.9, 8.2, 7.4, 4.7, 48, 1.7};
    case VehicleKind::PatrolBoat:
    case VehicleKind::CutterVessel:
    case VehicleKind::CargoVessel: // on the water only `top` matters
        return {9000, 4.7, 1.9, 3, 1, 1, 1, 1, 1, 10, 25, 0.5};
    case VehicleKind::PoliceHelicopter:
    case VehicleKind::RescueHelicopter: // on its skids; how it flies is in rotorSpec
        return {2900, 13, 2.4, 3, 1.4, 1, 1, 1, 1, 10, 1, 1.0};
    default:
        return {1500, 4.7, 1.9, 2.75, 0.55, 2.9, 2.9, 8.2, 7.4, 5.0, 52, 1.6};
    }
}
/// What a vehicle on wheels or a boat carries and uses; a helicopter burns by the second, see rotorSpec.
struct Tank {
    double litres, per100km;
    constexpr double range() const { return litres / per100km * 100000; } ///< metres
};
constexpr Tank tankOf(VehicleKind k) {
    switch (k) {
    case VehicleKind::ArmouredResponse:
    case VehicleKind::ArmouredRescue:
        return Tank{140, 34};
    case VehicleKind::FireEngine:
    case VehicleKind::RescueTruck:
    case VehicleKind::RecoveryTruck:
    case VehicleKind::CommandVehicle:
        return Tank{220, 42};
    case VehicleKind::Ambulance:
    case VehicleKind::ForensicVan:
    case VehicleKind::SupportVan:
        return Tank{85, 18};
    case VehicleKind::PatrolBoat:
        return Tank{700, 260};
    case VehicleKind::CutterVessel:
        return Tank{9000, 1800};
    default:
        return Tank{68, 14};
    }
}

/// How a helicopter flies.
constexpr physics::RotorSpec rotorSpec(VehicleKind k) {
    //                                         mass  lift  drag    tilt  lag   climb sink cruise turn spool fuel burn
    constexpr physics::RotorSpec light{2700, 1.45, 0.00050, 0.40, 0.45, 8.0, 5.0, 58, 0.60, 28, 520, 0.050},
        medium{3900, 1.40, 0.00045, 0.38, 0.55, 7.5, 4.5, 62, 0.50, 32, 720, 0.070};
    return k == VehicleKind::PoliceHelicopter ? light : medium;
}
/// Length in metres, which is what a vehicle takes up in a queue or at the kerb.
constexpr double vehicleLength(VehicleKind k) { return vehicleSpec(k).length; }
constexpr double vehicleWidth(VehicleKind k) { return vehicleSpec(k).width; }
/// Seats for people under care or under arrest, besides those of the crew.
constexpr int passengerSeats(VehicleKind k) {
    switch (k) {
    case VehicleKind::ArmouredResponse:
    case VehicleKind::ArmouredRescue:
        return 4;
    case VehicleKind::CityBus:
        return 40;
    case VehicleKind::Ambulance:
    case VehicleKind::PatrolBoat:
        return 2;
    case VehicleKind::RecoveryTruck:
    case VehicleKind::PoliceHelicopter:
        return 1;
    default:
        return 3;
    }
}
constexpr bool patrols(VehicleKind k) {
    return k == VehicleKind::PatrolCar || k == VehicleKind::Suv || k == VehicleKind::UnmarkedCar ||
           k == VehicleKind::PatrolBoat || k == VehicleKind::CutterVessel;
}
constexpr double vehiclePrice(VehicleKind k) {
    constexpr double price[] = {68000, 82000,  52000,  420000,  240000, 780000, 310000, 2600000, 26000,  21000,   38000,
                                45000, 390000, 160000, 9000000, 190000, 115000, 460000, 138000,  380000, 3400000, 5200000};
    return price[static_cast<int>(k)];
}
/// Where somebody stands who has just got out of a seat: metres ahead of the middle and to the right of it. The driver sits on
/// the left; the seats behind those of a cab share the doors at the side, and patients leave an ambulance at the back.
struct DoorPlace {
    double x = 0, y = 0;
};
constexpr DoorPlace vehicleDoor(VehicleKind k, int seat) {
    const double length = vehicleLength(k), side = vehicleWidth(k) / 2 + 0.4;
    if (k == VehicleKind::Ambulance && seat >= 2) return {-length / 2 - 0.6, seat % 2 ? 0.5 : -0.5};
    if (isAircraft(k)) return {seat < 2 ? 1.9 : 0.3, seat % 2 ? side + 0.3 : -side - 0.3}; // patients through the sliding door
    const double cab = length > 6 ? length / 2 - 1.7 : 0.4;
    return {cab - 1.1 * (seat / 2 % 2), seat % 2 ? side : -side};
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
    case VehicleKind::RescueHelicopter:
        return c == Capability::Medical;
    case VehicleKind::FireEngine:
        return c == Capability::Fire || c == Capability::Rescue;
    case VehicleKind::RescueTruck:
        return c == Capability::Rescue;
    case VehicleKind::ForensicVan:
        return c == Capability::Forensic;
    case VehicleKind::CommandVehicle:
        return c == Capability::Command;
    case VehicleKind::PatrolBoat:
    case VehicleKind::CutterVessel:
        return c == Capability::Marine;
    default:
        return false;
    }
}

} // namespace metro
