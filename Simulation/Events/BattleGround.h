// SPDX-License-Identifier: Apache-2.0
#pragma once
// What the shared combat core has to know about this city: walls, doors, rooms, stairs and parked vehicles. Streets and rooms
// answer the same questions, so that people fight in both by the same rules.
#include "Combat/Engine.h"
#include "World/Interior.h"
#include "World/Simulation.h"

namespace metro {

class BattleGround : public combat::Environment {
  public:
    /// Vehicles that stand within `reach` of (x, y) are looked up once. The object lasts for one second of the city.
    BattleGround(const Simulation& sim, double x, double y, double reach, const std::vector<Shelter>* more = nullptr);
    bool sees(const combat::Spot& a, const combat::Spot& b) const override;
    double move(int64_t who, combat::Spot& me, const combat::Spot& goal, double metres) override;
    bool free(const combat::Spot& at) const override;
    double shelter(const combat::Spot& me, const combat::Spot& from) const override;
    void shelters(const combat::Spot& me, const combat::Spot& threat, double reach,
                  std::vector<combat::Spot>& out) const override;

  private:
    const Simulation& s_;
    std::vector<Simulation::StandingCar> cars_; ///< and what lies about on open ground, which is as good
    size_t vehicles_ = 0;                       ///< how many of them are vehicles
};

} // namespace metro
