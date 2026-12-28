// SPDX-License-Identifier: Apache-2.0
// Name, age and appearance of a resident. All follow from one number that a person keeps for life, so they never change and
// cost a save almost nothing.
#pragma once
#include "Core/Rng.h"

#include <string>

namespace metro {

struct Identity {
    std::string name;
    int age = 30;      ///< years, on the first day
    int build = 0;     ///< which body model: 0..3
    int clothes = 0;   ///< colour of the clothing, 0..11
    double pace = 1.4; ///< walking speed in m/s
};
Identity identityOf(int look);
std::string makeName(Rng& r);

} // namespace metro
