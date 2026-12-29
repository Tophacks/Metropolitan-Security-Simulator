// SPDX-License-Identifier: Apache-2.0
#include "Core/Json.h"

namespace metro {

void appendQuoted(std::string& out, std::string_view s) {
    static const char* hex = "0123456789abcdef";
    out += '"';
    for (char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        if (c == '"' || c == '\\')
            (out += '\\') += ch;
        else if (c == '\n')
            out += "\\n";
        else if (c < 0x20)
            ((out += "\\u00") += hex[c >> 4]) += hex[c & 15];
        else
            out += ch;
    }
    out += '"';
}

void appendNumber(std::string& out, double v) {
    if (v == 0) v = 0;   // "-0" would be read back as 0, and a loaded city must equal the saved one
    if (!(v - v == 0)) { // NaN and infinities have no JSON form
        out += "null";
        return;
    }
    char b[40];
    auto r = std::to_chars(b, b + sizeof b, v);
    out.append(b, r.ptr);
}

namespace {

class Parser {
  public:
    Parser(std::string_view s, std::string& e) : p(s.data()), begin(s.data()), end(s.data() + s.size()), error(e) {}

    bool document(Json& out) {
        if (!value(out, 0)) return false;
        skip();
        return p == end || fail("trailing characters");
    }

  private:
    const char* p;
    const char* begin;
    const char* end;
    std::string& error;

    bool fail(const char* why) {
        if (error.empty()) error = std::string(why) + " at byte " + std::to_string(p - begin);
        return false;
    }
    void skip() {
        while (p < end && (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r')) ++p;
    }
    bool literal(const char* word) {
        for (const char* w = word; *w; ++w, ++p)
            if (p >= end || *p != *w) return fail("bad literal");
        return true;
    }

    bool value(Json& out, int depth) {
        if (depth > 64) return fail("nested too deeply");
        skip();
        if (p >= end) return fail("unexpected end");
        switch (*p) {
        case '{':
            return object(out, depth);
        case '[':
            return array(out, depth);
        case '"':
            out.type = Json::Type::String;
            return string(out.text);
        case 't':
            out.type = Json::Type::Bool;
            out.boolean = true;
            return literal("true");
        case 'f':
            out.type = Json::Type::Bool;
            return literal("false");
        case 'n':
            return literal("null");
        default:
            return number(out);
        }
    }

    bool number(Json& out) {
        const char* s = p;
        bool real = false;
        while (p < end && ((*p >= '0' && *p <= '9') || *p == '-' || *p == '+' || *p == '.' || *p == 'e' || *p == 'E')) {
            real |= *p == '.' || *p == 'e' || *p == 'E';
            ++p;
        }
        if (!real) {
            auto r = std::from_chars(s, p, out.integer);
            if (r.ec == std::errc() && r.ptr == p) {
                out.type = Json::Type::Int;
                out.number = static_cast<double>(out.integer);
                return true;
            }
        }
        auto r = std::from_chars(s, p, out.number);
        if (r.ec != std::errc() || r.ptr != p || s == p) return fail("bad number");
        out.type = Json::Type::Double;
        return true;
    }

    bool hex4(unsigned& v) {
        v = 0;
        for (int i = 0; i < 4; ++i, ++p) {
            if (p >= end) return fail("bad escape");
            const char c = *p;
            const int d = c >= '0' && c <= '9'   ? c - '0'
                          : c >= 'a' && c <= 'f' ? c - 'a' + 10
                          : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                                 : -1;
            if (d < 0) return fail("bad escape");
            v = v * 16 + static_cast<unsigned>(d);
        }
        return true;
    }

    static void utf8(std::string& s, unsigned c) {
        auto put = [&](unsigned b) { s += static_cast<char>(b); };
        if (c < 0x80)
            put(c);
        else if (c < 0x800)
            put(0xC0 | (c >> 6)), put(0x80 | (c & 63));
        else if (c < 0x10000)
            put(0xE0 | (c >> 12)), put(0x80 | ((c >> 6) & 63)), put(0x80 | (c & 63));
        else
            put(0xF0 | (c >> 18)), put(0x80 | ((c >> 12) & 63)), put(0x80 | ((c >> 6) & 63)), put(0x80 | (c & 63));
    }

    bool string(std::string& s) {
        ++p;
        s.clear();
        while (p < end && *p != '"') {
            if (*p != '\\') {
                s += *p++;
                continue;
            }
            if (++p >= end) break;
            const char c = *p++;
            switch (c) {
            case 'n':
                s += '\n';
                break;
            case 't':
                s += '\t';
                break;
            case 'r':
                s += '\r';
                break;
            case 'b':
                s += '\b';
                break;
            case 'f':
                s += '\f';
                break;
            case 'u': {
                unsigned v;
                if (!hex4(v)) return false;
                if (v >= 0xD800 && v < 0xDC00) {
                    unsigned low;
                    if (end - p < 2 || p[0] != '\\' || p[1] != 'u') return fail("lone surrogate");
                    p += 2;
                    if (!hex4(low) || low < 0xDC00 || low > 0xDFFF) return fail("lone surrogate");
                    v = 0x10000 + ((v - 0xD800) << 10) + (low - 0xDC00);
                }
                utf8(s, v);
                break;
            }
            default:
                s += c;
            }
        }
        if (p >= end) return fail("unterminated string");
        ++p;
        return true;
    }

    bool array(Json& out, int depth) {
        out.type = Json::Type::Array;
        ++p;
        skip();
        if (p < end && *p == ']') return ++p, true;
        for (;;) {
            if (!value(out.items.emplace_back(), depth + 1)) return false;
            skip();
            if (p < end && *p == ',')
                ++p;
            else if (p < end && *p == ']')
                return ++p, true;
            else
                return fail("expected ',' or ']'");
        }
    }

    bool object(Json& out, int depth) {
        out.type = Json::Type::Object;
        ++p;
        skip();
        if (p < end && *p == '}') return ++p, true;
        for (;;) {
            skip();
            if (p >= end || *p != '"') return fail("expected a key");
            auto& m = out.members.emplace_back();
            if (!string(m.first)) return false;
            skip();
            if (p >= end || *p != ':') return fail("expected ':'");
            ++p;
            if (!value(m.second, depth + 1)) return false;
            skip();
            if (p < end && *p == ',')
                ++p;
            else if (p < end && *p == '}')
                return ++p, true;
            else
                return fail("expected ',' or '}'");
        }
    }
};

} // namespace

bool parseJson(std::string_view text, Json& out, std::string& error) {
    error.clear();
    out = Json{};
    return Parser(text, error).document(out);
}

} // namespace metro
