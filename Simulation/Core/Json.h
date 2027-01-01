// SPDX-License-Identifier: Apache-2.0
// Small JSON reader/writer and the archive used for saves, scenarios and state hashes. No exceptions (Unreal builds without
// them).
#pragma once
#include <array>
#include <charconv>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace metro {

struct JsonMember;

struct Json {
    enum class Type { Null, Bool, Int, Double, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    int64_t integer = 0;
    double number = 0;
    std::string text;
    std::vector<Json> items;
    std::vector<JsonMember> members;

    const Json* find(std::string_view key) const;
    bool isNumber() const { return type == Type::Int || type == Type::Double; }
    double asDouble(double fallback = 0) const { return isNumber() ? number : fallback; }
    int64_t asInt(int64_t fallback = 0) const {
        return type == Type::Int ? integer : type == Type::Double ? static_cast<int64_t>(number) : fallback;
    }
    std::string asString(const std::string& fallback = {}) const { return type == Type::String ? text : fallback; }
};

/// Defined after Json: a pair of an incomplete type would only compile with some standard libraries.
struct JsonMember {
    std::string first;
    Json second;
};
inline const Json* Json::find(std::string_view key) const {
    for (const auto& m : members)
        if (m.first == key) return &m.second;
    return nullptr;
}

/// Parses `text`. On failure returns false and describes the problem in `error`.
bool parseJson(std::string_view text, Json& out, std::string& error);
void appendQuoted(std::string& out, std::string_view s);
void appendNumber(std::string& out, double v);

inline uint64_t fnv1a(std::string_view s, uint64_t h = 0xcbf29ce484222325ull) {
    for (unsigned char c : s) h = (h ^ c) * 0x100000001b3ull;
    return h;
}

/// Writes any type that has an `io(archive, value)` overload. Doubles use the shortest text that parses back to the same bits.
class JsonWriter {
  public:
    static constexpr bool kReading = false;
    std::string out;

    template <class T> void operator()(const char* key, const T& v) {
        if (needComma) out += ',';
        appendQuoted(out, key);
        out += ':';
        write(v);
        needComma = true;
    }

    template <class T> void write(const T& v) {
        if constexpr (std::is_same_v<T, bool>)
            out += v ? "true" : "false";
        else if constexpr (std::is_enum_v<T>)
            appendInt(static_cast<int64_t>(v));
        else if constexpr (std::is_integral_v<T>)
            appendInt(static_cast<int64_t>(v));
        else if constexpr (std::is_floating_point_v<T>)
            appendNumber(out, v);
        else if constexpr (std::is_same_v<T, std::string>)
            appendQuoted(out, v);
        else {
            const bool saved = needComma;
            needComma = false;
            out += '{';
            io(*this, const_cast<T&>(v));
            out += '}';
            needComma = saved;
        }
    }
    template <class T> void write(const std::vector<T>& v) { writeItems(v.data(), v.size()); }
    void write(const std::vector<bool>&) = delete;
    template <class T, size_t N> void write(const std::array<T, N>& v) { writeItems(v.data(), N); }
    template <class T> void write(const std::map<std::string, T>& m) {
        out += '{';
        bool first = true;
        for (const auto& [k, v] : m) {
            if (!first) out += ',';
            first = false;
            appendQuoted(out, k);
            out += ':';
            write(v);
        }
        out += '}';
    }

  private:
    bool needComma = false;
    void appendInt(int64_t v) {
        char b[24];
        auto r = std::to_chars(b, b + sizeof b, v);
        out.append(b, r.ptr);
    }
    /// Counts instead of comparing iterators: for an array of arrays, optimised MSVC builds compared every inner row with the end
    /// of the first one and wrote the others as empty.
    template <class T> void writeItems(const T* items, size_t count) {
        out += '[';
        for (size_t i = 0; i < count; ++i) {
            if (i) out += ',';
            write(items[i]);
        }
        out += ']';
    }
};

/// Reads the same `io` overloads. Missing keys keep the member's default; wrong types are recorded in `error`.
class JsonReader {
  public:
    static constexpr bool kReading = true;
    const Json* node = nullptr;
    std::string error;

    explicit JsonReader(const Json& root) : node(&root) {}
    bool ok() const { return error.empty(); }

    template <class T> void operator()(const char* key, T& v) {
        if (const Json* n = node->find(key)) read(*n, v, key);
    }

    template <class T> void read(const Json& n, T& v, const char* key = "") {
        if constexpr (std::is_same_v<T, bool>) {
            if (n.type != Json::Type::Bool) return fail(key, "boolean");
            v = n.boolean;
        } else if constexpr (std::is_enum_v<T> || std::is_integral_v<T>) {
            if (n.type != Json::Type::Int) return fail(key, "integer");
            v = static_cast<T>(n.integer);
        } else if constexpr (std::is_floating_point_v<T>) {
            if (!n.isNumber()) return fail(key, "number");
            v = n.number;
        } else if constexpr (std::is_same_v<T, std::string>) {
            if (n.type != Json::Type::String) return fail(key, "string");
            v = n.text;
        } else {
            if (n.type != Json::Type::Object) return fail(key, "object");
            const Json* saved = node;
            node = &n;
            io(*this, v);
            node = saved;
        }
    }
    template <class T> void read(const Json& n, std::vector<T>& v, const char* key = "") {
        if (n.type != Json::Type::Array) return fail(key, "array");
        v.clear();
        v.resize(n.items.size());
        for (size_t i = 0; i < v.size(); ++i) read(n.items[i], v[i], key);
    }
    template <class T, size_t N> void read(const Json& n, std::array<T, N>& v, const char* key = "") {
        if (n.type != Json::Type::Array || n.items.size() > N) return fail(key, "array of the expected length");
        // Older saves know fewer kinds of something; what they do not mention keeps its default.
        for (size_t i = 0; i < n.items.size(); ++i) read(n.items[i], v[i], key);
    }
    template <class T> void read(const Json& n, std::map<std::string, T>& m, const char* key = "") {
        if (n.type != Json::Type::Object) return fail(key, "object");
        m.clear();
        for (const auto& [k, item] : n.members) read(item, m[k], key);
    }

  private:
    void fail(const char* key, const char* expected) {
        if (error.empty()) error = std::string("field '") + key + "' should be a " + expected;
    }
};

} // namespace metro
