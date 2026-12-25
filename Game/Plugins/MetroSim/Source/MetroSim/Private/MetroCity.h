// SPDX-License-Identifier: Apache-2.0
// The only door between Unreal code and the simulation core. Plain C++ without Unreal types, so it is compiled and tested without the
// engine (Tests/simulation/bridge_tests.cpp). Positions are metres with y pointing "down" the map, which matches Unreal's X and Y.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace metrobridge {

struct Agent {
    int64_t key = 0; ///< for life, the same after a save is loaded
    std::string asset;
    bool person = false;
    int agency = -1;
    int fidelity = 0; ///< 0 full, 1 reduced, 2 abstract
    double x = 0, y = 0, heading = 0; ///< heading in radians from +x toward +y
    bool emergency = false;
};
struct Lot {
    int id = 0, agency = -1, floors = 1;
    std::string asset;
    double x = 0, y = 0, width = 0, depth = 0;
    double front = 0;       ///< direction the entrance faces, in radians
    bool stretch = false;   ///< ordinary buildings are stretched to their lot; landmark buildings keep their proportions
    double condition = 1;
};
struct Road {
    int id = 0;
    std::string kind;
    double x1 = 0, y1 = 0, x2 = 0, y2 = 0, width = 0;
    bool closed = false;
};
/// One damaged component of a site, in city coordinates. Heading: the way its surface faces (a wall) or runs (a road).
struct Part {
    int cell = 0;
    double x = 0, y = 0, z = 0, width = 0, height = 0, heading = 0;
    double windows = 0, body = 0; ///< share lost
    double repaired = 0;          ///< 0..1
};
/// A piece of debris at rest.
struct Fragment {
    std::string asset;
    double size = 0, x = 0, y = 0, z = 0, yaw = 0, tilt = 0;
};
struct Site {
    int id = 0, stage = 0;
    int kind = 0, target = 0; ///< 0 road, 1 building, 2 vehicle, 3 street furniture, and which one
    double x = 0, y = 0, severity = 0;
    std::string material; ///< pre-fractured panel that this target is made of
    double fire = 0, smoke = 0;
    std::vector<Part> parts;
    std::vector<Fragment> debris;
    std::vector<std::pair<std::string, int>> props;
};
/// Street furniture. A broken piece names its broken model.
struct Fixture {
    std::string asset;
    double x = 0, y = 0, heading = 0;
};

class City {
public:
    City();
    ~City();
    City(const City&) = delete;
    City& operator=(const City&) = delete;

    /// Both return an empty string or a description of the problem.
    std::string create(const std::string& scenario, const std::string& incidentTypes, uint64_t seed);
    std::string load(const std::string& save);
    std::string save() const;

    void advance(double seconds);
    int64_t now() const;
    std::string clock() const;
    std::string stateJson() const;
    std::string mapJson() const;
    uint64_t hash() const;

    std::vector<Agent> agents(double x, double y) const;
    std::vector<Lot> lots() const;
    std::vector<Road> roads() const;
    /// Damage near a point, nearest first and within the simulation's budget. It is worked out from the damage records on every call, so a
    /// district that was streamed out looks the same when it returns. The view must not keep damage of its own.
    std::vector<Site> sites(double x, double y) const;
    std::string sitesJson(double x, double y) const;
    std::vector<Fixture> fixtures() const;
    /// The component nearest to a point, for report_impact; -1 lets the simulation choose.
    int cellNear(int kind, int target, double x, double y, double z) const;

    /// Issues a command by its name, e.g. "set_policy". Returns an empty string, or why it was refused.
    std::string command(const std::string& name, int a, int b, int c, double x);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace metrobridge
