#pragma once
// A small JSON reader for the launcher's update check (GitHub's release API answer and the release's
// FSWLauncher-update.json, launcher/core/update.h). Strict RFC 8259 text, UTF-8; \u escapes become UTF-8 (surrogate
// pairs joined). Numbers keep their text so sizes read back exactly. Nesting is limited (64) so hostile input cannot
// exhaust the stack.
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fsw::json {
struct Value {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    std::string text;  // String: the decoded text; Number: the number as written
    std::vector<Value> items;                            // Array
    std::vector<std::pair<std::string, Value>> members;  // Object, in file order

    bool isObject() const { return type == Type::Object; }
    bool isArray() const { return type == Type::Array; }
    bool isString() const { return type == Type::String; }
    // The member `key` of an object (the first one), or null.
    const Value* find(std::string_view key) const;
    // The string member `key`, or "" when it is missing or not a string.
    std::string str(std::string_view key) const;
    // The unsigned integer member `key` (digits only, below 2^64), or nothing.
    std::optional<uint64_t> u64(std::string_view key) const;
};

// Parses a whole document. Nothing (and `error` set) when it is not valid JSON.
std::optional<Value> parse(std::string_view text, std::string* error = nullptr);
}  // namespace fsw::json
