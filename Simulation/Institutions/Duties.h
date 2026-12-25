// SPDX-License-Identifier: Apache-2.0
// Fixed facts about the branches of an agency.
#pragma once
#include "World/Enums.h"

namespace metro {

/// What members of a branch do when they are on duty without a vehicle.
constexpr Duty deskDuty(Branch b) {
    switch (b) {
    case Branch::Investigation:
        return Duty::Casework;
    case Branch::ProfessionalStandards:
        return Duty::Standards;
    case Branch::Training:
        return Duty::Instruction;
    case Branch::Communications:
        return Duty::Dispatching;
    default:
        return Duty::Administration;
    }
}

} // namespace metro
