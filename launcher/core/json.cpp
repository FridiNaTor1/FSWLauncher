// See json.h.
#include "json.h"

namespace fsw::json {
namespace {
constexpr int kMaxDepth = 64;

struct Parser {
    std::string_view s;
    size_t i = 0;
    std::string error{};

    bool fail(const char* what) {
        if (error.empty()) error = std::string(what) + " at offset " + std::to_string(i);
        return false;
    }
    void space() {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i;
    }
    bool literal(std::string_view word) {
        if (s.substr(i, word.size()) != word) return fail("unexpected text");
        i += word.size();
        return true;
    }
    static void utf8(std::string& out, uint32_t c) {
        if (c < 0x80) {
            out += char(c);
        } else if (c < 0x800) {
            out += char(0xC0 | (c >> 6));
            out += char(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            out += char(0xE0 | (c >> 12));
            out += char(0x80 | ((c >> 6) & 0x3F));
            out += char(0x80 | (c & 0x3F));
        } else {
            out += char(0xF0 | (c >> 18));
            out += char(0x80 | ((c >> 12) & 0x3F));
            out += char(0x80 | ((c >> 6) & 0x3F));
            out += char(0x80 | (c & 0x3F));
        }
    }
    bool hex4(uint32_t& out) {
        if (i + 4 > s.size()) return fail("short \\u escape");
        out = 0;
        for (int k = 0; k < 4; ++k) {
            const char c = s[i++];
            out <<= 4;
            if (c >= '0' && c <= '9') out |= uint32_t(c - '0');
            else if (c >= 'a' && c <= 'f') out |= uint32_t(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') out |= uint32_t(c - 'A' + 10);
            else return fail("bad \\u escape");
        }
        return true;
    }
    bool string(std::string& out) {
        if (i >= s.size() || s[i] != '"') return fail("expected a string");
        ++i;
        for (;;) {
            if (i >= s.size()) return fail("unterminated string");
            const unsigned char c = static_cast<unsigned char>(s[i++]);
            if (c == '"') return true;
            if (c < 0x20) return fail("control character in a string");
            if (c != '\\') {
                out += char(c);
                continue;
            }
            if (i >= s.size()) return fail("unterminated escape");
            switch (s[i++]) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                uint32_t c1 = 0;
                if (!hex4(c1)) return false;
                if (c1 >= 0xD800 && c1 < 0xDC00) {  // a high surrogate: its low half must follow
                    uint32_t c2 = 0;
                    if (s.substr(i, 2) != "\\u") return fail("lone surrogate");
                    i += 2;
                    if (!hex4(c2)) return false;
                    if (c2 < 0xDC00 || c2 >= 0xE000) return fail("lone surrogate");
                    c1 = 0x10000 + ((c1 - 0xD800) << 10) + (c2 - 0xDC00);
                } else if (c1 >= 0xDC00 && c1 < 0xE000) {
                    return fail("lone surrogate");
                }
                utf8(out, c1);
                break;
            }
            default: return fail("bad escape");
            }
        }
    }
    bool number(Value& v) {
        const size_t start = i;
        if (i < s.size() && s[i] == '-') ++i;
        if (i >= s.size()) return fail("bad number");
        if (s[i] == '0') ++i;
        else if (s[i] >= '1' && s[i] <= '9')
            while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
        else return fail("bad number");
        if (i < s.size() && s[i] == '.') {
            ++i;
            if (i >= s.size() || s[i] < '0' || s[i] > '9') return fail("bad number");
            while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
        }
        if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
            ++i;
            if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
            if (i >= s.size() || s[i] < '0' || s[i] > '9') return fail("bad number");
            while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
        }
        v.type = Value::Type::Number;
        v.text = std::string(s.substr(start, i - start));
        return true;
    }
    bool value(Value& v, int depth) {
        if (depth >= kMaxDepth) return fail("nested too deeply");
        space();
        if (i >= s.size()) return fail("unexpected end");
        switch (s[i]) {
        case '{': {
            ++i;
            v.type = Value::Type::Object;
            space();
            if (i < s.size() && s[i] == '}') return ++i, true;
            for (;;) {
                space();
                std::string key;
                if (!string(key)) return false;
                space();
                if (i >= s.size() || s[i] != ':') return fail("expected ':'");
                ++i;
                Value member;
                if (!value(member, depth + 1)) return false;
                v.members.emplace_back(std::move(key), std::move(member));
                space();
                if (i < s.size() && s[i] == ',') {
                    ++i;
                    continue;
                }
                if (i < s.size() && s[i] == '}') return ++i, true;
                return fail("expected ',' or '}'");
            }
        }
        case '[': {
            ++i;
            v.type = Value::Type::Array;
            space();
            if (i < s.size() && s[i] == ']') return ++i, true;
            for (;;) {
                Value item;
                if (!value(item, depth + 1)) return false;
                v.items.push_back(std::move(item));
                space();
                if (i < s.size() && s[i] == ',') {
                    ++i;
                    continue;
                }
                if (i < s.size() && s[i] == ']') return ++i, true;
                return fail("expected ',' or ']'");
            }
        }
        case '"': v.type = Value::Type::String; return string(v.text);
        case 't': v.type = Value::Type::Bool, v.boolean = true; return literal("true");
        case 'f': v.type = Value::Type::Bool, v.boolean = false; return literal("false");
        case 'n': v.type = Value::Type::Null; return literal("null");
        default: return number(v);
        }
    }
};
}  // namespace

const Value* Value::find(std::string_view key) const {
    if (type != Type::Object) return nullptr;
    for (const auto& [k, v] : members)
        if (k == key) return &v;
    return nullptr;
}

std::string Value::str(std::string_view key) const {
    const Value* v = find(key);
    return v && v->type == Type::String ? v->text : std::string();
}

std::optional<uint64_t> Value::u64(std::string_view key) const {
    const Value* v = find(key);
    if (!v || v->type != Type::Number || v->text.empty() || v->text.size() > 20) return std::nullopt;
    uint64_t n = 0;
    for (char c : v->text) {
        if (c < '0' || c > '9') return std::nullopt;
        const uint64_t d = uint64_t(c - '0');
        if (n > (UINT64_MAX - d) / 10) return std::nullopt;
        n = n * 10 + d;
    }
    return n;
}

std::optional<Value> parse(std::string_view text, std::string* error) {
    Parser p{text};
    Value v;
    if (p.value(v, 0)) {
        p.space();
        if (p.i == text.size()) return v;
        p.fail("trailing text");
    }
    if (error) *error = p.error;
    return std::nullopt;
}
}  // namespace fsw::json
