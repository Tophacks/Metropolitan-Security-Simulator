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
    int64_t key = 0; ///< stable while the agent keeps moving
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
struct Site {
    int id = 0, stage = 0, building = -1, road = -1;
    double x = 0, y = 0, severity = 0;
    std::vector<std::pair<std::string, int>> props;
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
    std::vector<Site> sites() const;

    /// Issues a command by its name, e.g. "set_policy". Returns an empty string, or why it was refused.
    std::string command(const std::string& name, int a, int b, int c, double x);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace metrobridge
