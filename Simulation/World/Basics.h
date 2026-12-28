// SPDX-License-Identifier: Apache-2.0
// Identifiers, simulated time and small helpers shared by every state header.
#pragma once
#include <cstddef>
#include <cstdint>

namespace metro {

using Id = int32_t;
using SimTime = int64_t; ///< seconds since midnight of day 0
constexpr Id kNone = -1;
constexpr SimTime kMinute = 60, kHour = 3600, kDay = 86400;
constexpr int kDaysPerMonth = 30, kDaysPerYear = 360;

template <class E> constexpr size_t idx(E e) { return static_cast<size_t>(e); }
constexpr double clamp01(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
constexpr double lerp(double a, double b, double t) { return a + (b - a) * t; }

} // namespace metro
