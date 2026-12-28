// SPDX-License-Identifier: Apache-2.0
#include "Transportation/Town12Graph.h"

#include <chrono>
#include <fstream>
#include <iostream>
#include <sstream>

int main(int argc, char** argv) {
    using namespace metro::town12;
    const auto start = std::chrono::steady_clock::now();
    Graph graph;
    std::string error;
    const std::string fixture = R"({
        "schema":1,"source_sha256":"0000000000000000000000000000000000000000000000000000000000000000",
        "frame":{"units":"metres","axes":"CARLA x-forward, y-right, z-up, yaw degrees",
        "geometry_fields":["s","x","y","z","yaw","pitch","lane_width"]},
        "summary":{"passed":true},"lanes":[
        {"id":[1,0,-1],"geometry":[[0,0,0,0,0,0,3],[10,10,0,0,0,0,3]],"successors":[[2,0,-1]]},
        {"id":[2,0,-1],"geometry":[[0,10,0,0,0,0,3],[10,20,0,0,0,0,3]],"successors":[]}]})";
    if (!graph.load(fixture, error) || graph.route(0, 1).lanes.size() != 2 ||
        graph.route(0, 1).metres != 20 || !graph.route(1, 0).lanes.empty() ||
        graph.position(0, 5) != Vec{5, 0, 0} || graph.project({15, 1, 0}).lane != 1 ||
        graph.load("{}", error) || graph.lanes.size() != 2) {
        std::cerr << "fixture failed: " << error << '\n';
        return 1;
    }
    if (argc == 1) return 0;
    std::ifstream file(argv[1], std::ios::binary);
    std::ostringstream stream;
    stream << file.rdbuf();
    if (!file || !graph.load(stream.str(), error) ||
        graph.sourceHash != "f98c73781417021cd0e9821bad3fecd69a192b837ade0b9aed12be3cfe69d32e") {
        std::cerr << "Town12 import failed: " << error << '\n';
        return 1;
    }
    size_t edges = 0, points = 0, routes = 0;
    double maxGap = 0, totalRoute = 0;
    for (size_t i = 0; i < graph.lanes.size(); ++i) {
        points += graph.lanes[i].samples.size();
        for (size_t j : graph.lanes[i].next) {
            ++edges;
            maxGap = std::max(maxGap, distance(graph.lanes[i].samples.back().position,
                                              graph.lanes[j].samples.front().position));
            if ((i % 47) == 0) {
                const Route route = graph.route(i, j);
                if (route.lanes.empty() || route.lanes.front() != i || route.lanes.back() != j) return 1;
                totalRoute += route.metres;
                ++routes;
            }
        }
    }
    size_t crossCity = 0, unreachable = 0;
    double longest = 0;
    for (size_t i = 0; i < 64; ++i) {
        const size_t a = (i * 113 + 17) % graph.lanes.size();
        const size_t b = (i * 317 + graph.lanes.size() / 2) % graph.lanes.size();
        const Route r = graph.route(a, b);
        if (r.lanes.empty()) { ++unreachable; continue; }
        if (r.lanes.front() != a || r.lanes.back() != b || r.lanes != graph.route(a, b).lanes) return 1;
        for (size_t j = 1; j < r.lanes.size(); ++j) {
            const auto& next = graph.lanes[r.lanes[j - 1]].next;
            if (std::find(next.begin(), next.end(), r.lanes[j]) == next.end()) return 1;
        }
        longest = std::max(longest, r.metres);
        ++crossCity;
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    std::cout << "Native Town12 import: " << graph.lanes.size() << " lanes, " << points << " points, "
              << edges << " directed connections, " << routes << " checked routes, "
              << totalRoute << " m sum, largest transition gap " << maxGap << " m, " << ms << " ms elapsed\n";
    std::cout << "64 sampled arbitrary lane pairs: " << crossCity << " reachable, " << unreachable
              << " unreachable, longest route " << longest << " m\n";
    return graph.lanes.size() != 7810 || points != 232754 || edges != 10401 || routes == 0 || crossCity == 0 || longest < 1000;
}
