// SPDX-License-Identifier: Apache-2.0
// Deterministic random numbers. Standard-library distributions are avoided on purpose: their output differs between vendors.
#pragma once
#include <cmath>
#include <cstdint>

namespace metro {

/// SplitMix64. One 64-bit word of state, so a stream is trivially saved.
struct Rng {
    uint64_t state = 0;

    uint64_t next() {
        state += 0x9E3779B97F4A7C15ull;
        uint64_t z = state;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    /// Uniform in [0, 1).
    double uniform() { return static_cast<double>(next() >> 11) * (1.0 / 9007199254740992.0); }
    double range(double lo, double hi) { return lo + (hi - lo) * uniform(); }
    /// Uniform integer in [0, n). Returns 0 for n <= 0.
    int index(int n) { return n <= 0 ? 0 : static_cast<int>(next() % static_cast<uint64_t>(n)); }
    int between(int lo, int hi) { return lo + index(hi - lo + 1); }
    bool chance(double p) { return uniform() < p; }
    /// Approximately normal (Irwin-Hall, 12 uniforms). Bounded to +/- 6 sigma and free of libm calls.
    double normal(double mean, double sd) {
        double s = -6.0;
        for (int i = 0; i < 12; ++i) s += uniform();
        return mean + sd * s;
    }
    double exponential(double mean) { return -std::log(1.0 - uniform()) * mean; }
};

/// Independent streams, so that a change in one subsystem does not shift the random numbers of another.
enum class Stream : int {
    World,
    Population,
    Traffic,
    Events,
    Dispatch,
    Institutions,
    Intelligence,
    Recovery,
    Economy,
    Operations,
    Count
};

} // namespace metro
