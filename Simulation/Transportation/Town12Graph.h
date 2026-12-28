// SPDX-License-Identifier: Apache-2.0
// Directed imported lane geometry. Independent of the legacy undirected
// grid so the two worlds cannot accidentally be mixed.
#pragma once
#include "Core/Json.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <queue>

namespace metro::town12 {

using Key = std::array<int64_t, 3>; // OpenDRIVE road, section, lane
using Vec = std::array<double, 3>;  // CARLA metres, x-forward/y-right/z-up
struct Sample {
    Vec position{};
    double s = 0, yaw = 0, pitch = 0, width = 0;
};
struct Lane {
    Key key{};
    std::vector<Sample> samples;
    std::vector<double> distance;
    std::vector<size_t> next;
};
struct Projection {
    size_t lane = 0;
    double distance = 0, error = std::numeric_limits<double>::infinity();
};
struct Route {
    std::vector<size_t> lanes;
    double metres = 0;
};

inline double distance(Vec a, Vec b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

class Graph {
  public:
    std::string sourceHash;
    std::vector<Lane> lanes;

    bool load(std::string_view input, std::string& error) {
        // Transactional: malformed input never leaves a partially usable graph.
        Json root;
        if (!parseJson(input, root, error)) return false;
        auto fail = [&](const char* why) {
            error = why;
            return false;
        };
        const Json* schema = root.find("schema");
        const Json* source = root.find("source_sha256");
        const Json* frame = root.find("frame");
        const Json* summary = root.find("summary");
        const Json* items = root.find("lanes");
        if (!schema || schema->type != Json::Type::Int || schema->integer != 1 || !source || source->type != Json::Type::String ||
            source->text.size() != 64 || source->text.find_first_not_of("0123456789abcdef") != std::string::npos || !frame ||
            !summary || !items || items->type != Json::Type::Array || items->items.empty())
            return fail("invalid lane graph schema");
        const Json* units = frame->find("units");
        const Json* axes = frame->find("axes");
        const Json* passed = summary->find("passed");
        if (!units || units->asString() != "metres" || !axes ||
            axes->asString() != "CARLA x-forward, y-right, z-up, yaw degrees" || !passed || passed->type != Json::Type::Bool ||
            !passed->boolean)
            return fail("unverified source or coordinate frame");
        const Json* fields = frame->find("geometry_fields");
        const std::array<std::string, 7> expected = {"s", "x", "y", "z", "yaw", "pitch", "lane_width"};
        if (!fields || fields->type != Json::Type::Array || fields->items.size() != expected.size())
            return fail("unknown geometry fields");
        for (size_t i = 0; i < expected.size(); ++i)
            if (fields->items[i].asString() != expected[i]) return fail("unknown geometry fields");

        Graph built;
        built.sourceHash = source->text;
        std::map<Key, size_t> ids;
        auto keyOf = [](const Json& value, Key& key) {
            if (value.type != Json::Type::Array || value.items.size() != 3) return false;
            for (size_t i = 0; i < 3; ++i) {
                if (value.items[i].type != Json::Type::Int) return false;
                key[i] = value.items[i].integer;
            }
            return key[0] >= 0 && key[1] >= 0 && key[2] != 0;
        };
        for (const Json& raw : items->items) {
            Lane lane;
            const Json* id = raw.find("id");
            const Json* points = raw.find("geometry");
            const Json* links = raw.find("successors");
            if (!id || !keyOf(*id, lane.key) || !ids.emplace(lane.key, built.lanes.size()).second || !points ||
                points->type != Json::Type::Array || points->items.size() < 2 || !links || links->type != Json::Type::Array)
                return fail("invalid or duplicate driving lane");
            for (const Json& p : points->items) {
                if (p.type != Json::Type::Array || p.items.size() != 7) return fail("invalid geometry sample");
                std::array<double, 7> v{};
                for (size_t j = 0; j < v.size(); ++j) {
                    if (!p.items[j].isNumber() || !std::isfinite(p.items[j].number))
                        return fail("nonfinite or invalid geometry sample");
                    v[j] = p.items[j].number;
                }
                if (v[6] <= 0) return fail("nonpositive lane width");
                Sample sample{{v[1], v[2], v[3]}, v[0], v[4], v[5], v[6]};
                if (lane.samples.empty())
                    lane.distance.push_back(0);
                else {
                    const double step = distance(lane.samples.back().position, sample.position);
                    if (!std::isfinite(step)) return fail("invalid geometry length");
                    lane.distance.push_back(lane.distance.back() + step);
                }
                lane.samples.push_back(sample);
            }
            if (lane.distance.back() <= 0) return fail("zero-length lane");
            const bool forward = lane.samples.back().s > lane.samples.front().s;
            for (size_t j = 1; j < lane.samples.size(); ++j)
                if (forward ? lane.samples[j].s <= lane.samples[j - 1].s : lane.samples[j].s >= lane.samples[j - 1].s)
                    return fail("lane samples not in travel order");
            built.lanes.push_back(std::move(lane));
        }
        for (size_t i = 0; i < built.lanes.size(); ++i) {
            for (const Json& link : items->items[i].find("successors")->items) {
                Key key;
                if (!keyOf(link, key) || !ids.contains(key)) return fail("unknown successor");
                const size_t target = ids.at(key);
                auto& next = built.lanes[i].next;
                if (target == i || std::find(next.begin(), next.end(), target) != next.end())
                    return fail("duplicate or self successor");
                next.push_back(target);
            }
        }
        *this = std::move(built);
        error.clear();
        return true;
    }

    // Exact projection onto sampled 3D lane segments (including bridges).
    // Use for placement, not every simulation tick.
    Projection project(Vec p) const {
        Projection best;
        for (size_t i = 0; i < lanes.size(); ++i) {
            const auto& lane = lanes[i];
            for (size_t j = 1; j < lane.samples.size(); ++j) {
                const Vec a = lane.samples[j - 1].position, b = lane.samples[j].position;
                double dot = 0, squared = 0;
                for (size_t k = 0; k < 3; ++k) {
                    const double d = b[k] - a[k];
                    dot += (p[k] - a[k]) * d;
                    squared += d * d;
                }
                if (squared <= 0) continue;
                const double t = std::clamp(dot / squared, 0.0, 1.0);
                Vec q{};
                for (size_t k = 0; k < 3; ++k) q[k] = a[k] + t * (b[k] - a[k]);
                const double e = distance(p, q);
                if (e < best.error) best = {i, lane.distance[j - 1] + t * (lane.distance[j] - lane.distance[j - 1]), e};
            }
        }
        return best;
    }

    Vec position(size_t index, double metres) const {
        const auto& lane = lanes.at(index);
        metres = std::clamp(metres, 0.0, lane.distance.back());
        const auto end = std::upper_bound(lane.distance.begin(), lane.distance.end(), metres);
        if (end == lane.distance.end()) return lane.samples.back().position;
        const size_t j = static_cast<size_t>(end - lane.distance.begin());
        if (j == 0) return lane.samples.front().position;
        const double t = (metres - lane.distance[j - 1]) / (lane.distance[j] - lane.distance[j - 1]);
        Vec p{};
        for (size_t k = 0; k < 3; ++k) p[k] = lane.samples[j - 1].position[k] * (1 - t) + lane.samples[j].position[k] * t;
        return p;
    }

    // Dijkstra over the supplied directed topology: no inferred shortcuts, no
    // reverse travel, no shoulder transitions. Cost includes the geometry gap.
    Route route(size_t start, size_t finish) const {
        if (start >= lanes.size() || finish >= lanes.size()) return {};
        const size_t none = lanes.size();
        std::vector<double> cost(none, std::numeric_limits<double>::infinity());
        std::vector<size_t> previous(none, none);
        using QueueEntry = std::pair<double, size_t>;
        std::priority_queue<QueueEntry, std::vector<QueueEntry>, std::greater<QueueEntry>> queue;
        cost[start] = lanes[start].distance.back();
        queue.emplace(cost[start], start);
        while (!queue.empty()) {
            const auto [value, current] = queue.top();
            queue.pop();
            if (value != cost[current]) continue;
            if (current == finish) break;
            for (size_t next : lanes[current].next) {
                const double candidate = value +
                                         distance(lanes[current].samples.back().position, lanes[next].samples.front().position) +
                                         lanes[next].distance.back();
                if (candidate < cost[next]) {
                    cost[next] = candidate;
                    previous[next] = current;
                    queue.emplace(candidate, next);
                }
            }
        }
        if (!std::isfinite(cost[finish])) return {};
        Route result;
        result.metres = cost[finish];
        for (size_t i = finish; i != none; i = previous[i]) result.lanes.push_back(i);
        std::reverse(result.lanes.begin(), result.lanes.end());
        return result;
    }
};

} // namespace metro::town12
