// MSix UI — JSON values, strict parser and serializer.
//
// The bridge parses messages written by untrusted page code, so the parser is strict
// RFC 8259 with explicit limits: no comments, no trailing commas, no NaN/Infinity, no
// duplicate object keys, valid UTF-8 only, unpaired surrogate escapes rejected, and a
// maximum nesting depth. Numbers are IEEE doubles; integers are exact up to 2^53.
#pragma once

#include "msix/ui/export.hpp"
#include "msix/ui/result.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace msix::ui::json {

enum class Type { null, boolean, number, string, array, object };

MSIX_UI_API const char* to_string(Type t) noexcept;

class Value;
using Array = std::vector<Value>;
using Member = std::pair<std::string, Value>;
/// Objects keep insertion order; keys are unique (the parser rejects duplicates).
using Object = std::vector<Member>;

/// Largest integer a double (and JavaScript) represents exactly: 2^53 - 1.
inline constexpr std::int64_t max_safe_integer = 9007199254740991LL;

class Value {
public:
    Value() noexcept : v_(nullptr) {}
    Value(std::nullptr_t) noexcept : v_(nullptr) {}
    Value(bool b) noexcept : v_(b) {}
    Value(int n) noexcept : v_(static_cast<double>(n)) {}
    Value(std::int64_t n) noexcept : v_(static_cast<double>(n)) {}
    Value(std::uint32_t n) noexcept : v_(static_cast<double>(n)) {}
    Value(double d) noexcept : v_(d) {}
    Value(const char* s) : v_(std::string(s)) {}
    Value(std::string s) noexcept : v_(std::move(s)) {}
    Value(std::string_view s) : v_(std::string(s)) {}
    Value(Array a) noexcept : v_(std::move(a)) {}
    Value(Object o) noexcept : v_(std::move(o)) {}

    /// Object literal helper: Value::object({{"a", 1}, {"b", "x"}}).
    static Value object(std::initializer_list<Member> members = {}) { return Value(Object(members)); }
    static Value array(std::initializer_list<Value> items = {}) { return Value(Array(items)); }

    Type type() const noexcept { return static_cast<Type>(v_.index()); }
    bool is_null() const noexcept { return type() == Type::null; }
    bool is_bool() const noexcept { return type() == Type::boolean; }
    bool is_number() const noexcept { return type() == Type::number; }
    bool is_string() const noexcept { return type() == Type::string; }
    bool is_array() const noexcept { return type() == Type::array; }
    bool is_object() const noexcept { return type() == Type::object; }
    /// A number with no fractional part within +-(2^53 - 1).
    bool is_integer() const noexcept {
        if (!is_number()) return false;
        const double d = std::get<double>(v_);
        return std::floor(d) == d && std::fabs(d) <= static_cast<double>(max_safe_integer);
    }

    bool as_bool() const { return std::get<bool>(v_); }
    double as_number() const { return std::get<double>(v_); }
    std::int64_t as_int() const { return static_cast<std::int64_t>(std::get<double>(v_)); }
    const std::string& as_string() const { return std::get<std::string>(v_); }
    const Array& as_array() const { return std::get<Array>(v_); }
    Array& as_array() { return std::get<Array>(v_); }
    const Object& as_object() const { return std::get<Object>(v_); }
    Object& as_object() { return std::get<Object>(v_); }

    /// Object member lookup; nullptr when absent or when this is not an object.
    const Value* find(std::string_view key) const noexcept {
        if (!is_object()) return nullptr;
        for (const auto& [k, v] : std::get<Object>(v_))
            if (k == key) return &v;
        return nullptr;
    }
    /// Typed lookups with a fallback for absent or wrongly typed members.
    std::string get_string(std::string_view key, std::string fallback = {}) const {
        const Value* v = find(key);
        return v && v->is_string() ? v->as_string() : std::move(fallback);
    }
    double get_number(std::string_view key, double fallback = 0) const {
        const Value* v = find(key);
        return v && v->is_number() ? v->as_number() : fallback;
    }
    std::int64_t get_int(std::string_view key, std::int64_t fallback = 0) const {
        const Value* v = find(key);
        return v && v->is_integer() ? v->as_int() : fallback;
    }
    bool get_bool(std::string_view key, bool fallback = false) const {
        const Value* v = find(key);
        return v && v->is_bool() ? v->as_bool() : fallback;
    }

    /// Sets (or replaces) an object member. Converts null to an empty object first.
    Value& set(std::string key, Value value) {
        if (is_null()) v_ = Object{};
        auto& o = std::get<Object>(v_);
        for (auto& [k, v] : o)
            if (k == key) {
                v = std::move(value);
                return *this;
            }
        o.emplace_back(std::move(key), std::move(value));
        return *this;
    }
    /// Appends to an array. Converts null to an empty array first.
    Value& push(Value value) {
        if (is_null()) v_ = Array{};
        std::get<Array>(v_).push_back(std::move(value));
        return *this;
    }

    friend bool operator==(const Value& a, const Value& b) { return a.v_ == b.v_; }

private:
    std::variant<std::nullptr_t, bool, double, std::string, Array, Object> v_;
};

struct ParseLimits {
    std::size_t max_depth = 32;          ///< Nesting of arrays and objects.
    std::size_t max_string_bytes = 65536; ///< Any single string after unescaping.
    std::size_t max_members = 4096;      ///< Members of one object or items of one array.
};

/// Strict parse of a complete JSON text (surrounding whitespace allowed).
/// Errors are Errc::parse_error with "offset N: reason".
MSIX_UI_API Result<Value> parse(std::string_view text, const ParseLimits& limits = {});

/// Compact serialization. '<', '>', '&', U+2028 and U+2029 are escaped so the output
/// is also safe to embed in HTML and in JavaScript source. Non-finite numbers are
/// written as null.
MSIX_UI_API std::string serialize(const Value& value);

/// True when every byte sequence in `s` is well-formed UTF-8 (no overlongs, no
/// surrogates, nothing above U+10FFFF).
MSIX_UI_API bool is_valid_utf8(std::string_view s) noexcept;

} // namespace msix::ui::json
