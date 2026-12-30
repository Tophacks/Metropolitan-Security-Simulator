// SPDX-License-Identifier: Apache-2.0
// Sine and cosine that are the same to the last bit with every compiler. The functions of the C++ library differ there, and a
// crash makes a whole city out of that bit. Worked out with twice the digits of a double and rounded once; only + - * / are used.
#pragma once

#include <cmath>

namespace metro::physics {

struct Heading {
    double cos = 1, sin = 0;
};

namespace detail {
struct Wide { ///< an unevaluated sum of a double and a much smaller one
    double hi = 0, lo = 0;
};
constexpr Wide sum(double a, double b) {
    const double s = a + b, t = s - a;
    return {s, (a - (s - t)) + (b - t)};
}
constexpr Wide product(double a, double b) {
    constexpr double kSplit = 134217729; // 2^27 + 1
    const double p = a * kSplit, q = b * kSplit, ah = p - (p - a), bh = q - (q - b), al = a - ah, bl = b - bh, m = a * b;
    return {m, ((ah * bh - m) + ah * bl + al * bh) + al * bl};
}
constexpr Wide add(Wide a, Wide b) {
    const Wide s = sum(a.hi, b.hi);
    return sum(s.hi, s.lo + (a.lo + b.lo));
}
constexpr Wide times(Wide a, Wide b) {
    const Wide p = product(a.hi, b.hi);
    return sum(p.hi, p.lo + (a.hi * b.lo + a.lo * b.hi));
}
constexpr Wide over(Wide a, double b) {
    const double q = a.hi / b;
    const Wide p = product(q, b);
    return sum(q, ((a.hi - p.hi) - p.lo + a.lo) / b);
}
/// first - first r²/(n(n+1)) + ..., the series of the sine from n = 2 and of the cosine from n = 1
constexpr double series(Wide first, Wide square, int n) {
    Wide term = first, total = first;
    for (int k = 0; k < 15; ++k, n += 2) {
        term = over(times(term, square), -static_cast<double>(n * (n + 1)));
        total = add(total, term);
    }
    return total.hi;
}
} // namespace detail

/// For angles up to about a million radians.
inline Heading headingOf(double angle) {
    using namespace detail;
    // A quarter turn in parts so short that their products with the number of quarter turns are exact.
    constexpr double kFirst = 1.57079632673412561417e+00, kSecond = 6.07710050630396597660e-11,
                     kThird = 2.02226624879595063154e-21;
    const double turns = std::floor(angle / 1.57079632679489661923 + 0.5);
    const Wide rest = add(add(sum(angle, -turns * kFirst), {-turns * kSecond, 0}), {-turns * kThird, 0});
    const Wide square = times(rest, rest);
    const double s = series(rest, square, 2), c = series({1, 0}, square, 1);
    switch (static_cast<int>(turns - 4 * std::floor(turns / 4))) {
    case 0:
        return {c, s};
    case 1:
        return {-s, c};
    case 2:
        return {-c, -s};
    default:
        return {s, -c};
    }
}

} // namespace metro::physics
