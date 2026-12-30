// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <string>

namespace metro {
class Simulation;
/// Engagements around a point, with everybody in them and what happened in the last seconds. With `ground` also the walls and
/// obstacles; these only change when a vehicle comes or goes.
std::string engagementsJson(const Simulation& sim, double x, double y, double radius, bool ground);
/// One of them in full, with the record of force as those see it who review it. "null" when there is none.
std::string engagementJson(const Simulation& sim, int id, bool ground);
} // namespace metro
