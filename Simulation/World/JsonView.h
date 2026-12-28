// SPDX-License-Identifier: Apache-2.0
// Helpers for writing view JSON by hand.
#pragma once
#include "Core/Json.h"

#include <cmath>

namespace metro {

/// Builds JSON objects field by field.
class Obj {
  public:
    explicit Obj(std::string& o) : out(o) { out += '{'; }
    ~Obj() { out += '}'; }
    Obj(const Obj&) = delete;
    Obj& operator=(const Obj&) = delete;
    std::string& key(const char* k) {
        if (!first) out += ',';
        first = false;
        appendQuoted(out, k);
        out += ':';
        return out;
    }
    void str(const char* k, std::string_view v) { appendQuoted(key(k), v); }
    void num(const char* k, double v, int decimals = 3) {
        const double p = decimals == 0 ? 1 : decimals == 1 ? 10 : decimals == 2 ? 100 : 1000;
        appendNumber(key(k), std::round(v * p) / p + 0.0);
    }
    void integer(const char* k, int64_t v) { key(k) += std::to_string(v); }
    void flag(const char* k, bool v) { key(k) += v ? "true" : "false"; }
    void strings(const char* k, const std::vector<std::string>& v, size_t last = 1000) {
        key(k) += '[';
        for (size_t i = v.size() > last ? v.size() - last : 0, n = 0; i < v.size(); ++i, ++n) {
            if (n) out += ',';
            appendQuoted(out, v[i]);
        }
        out += ']';
    }

  private:
    std::string& out;
    bool first = true;
};

template <class V, class F> void list(std::string& out, const V& items, F&& each) {
    out += '[';
    bool first = true;
    for (const auto& i : items) {
        const size_t before = out.size();
        if (!first) out += ',';
        const size_t start = out.size();
        each(i);
        if (out.size() == start)
            out.resize(before); // the callback skipped this item
        else
            first = false;
    }
    out += ']';
}

} // namespace metro
