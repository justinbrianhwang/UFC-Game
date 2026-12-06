#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

// Small, strict JSON value for the local live-simulation protocol (RFC 8259 subset, UTF-8 text).
// Parsing is bounded (nesting depth, input size is limited by the caller), rejects trailing data,
// duplicate object keys, invalid escapes and invalid UTF-8, and never executes or loads anything.
// Numbers are kept as their validated source text so 64-bit integers survive without rounding;
// asInt/asUInt/asDouble convert on request with range checks.
namespace json {

class Value {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    Value() = default;
    static Value null() { return Value(); }
    static Value boolean(bool b);
    static Value number(double d);              // written with %.17g (exact round trip for double)
    static Value number32(float f);             // written with %.9g (exact round trip for float)
    static Value integer(long long i);
    static Value unsignedInteger(unsigned long long u);
    static Value string(std::string s);
    static Value array();
    static Value object();

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool isBool() const { return type_ == Type::Bool; }
    bool isNumber() const { return type_ == Type::Number; }
    bool isString() const { return type_ == Type::String; }
    bool isArray() const { return type_ == Type::Array; }
    bool isObject() const { return type_ == Type::Object; }

    bool asBool() const;                         // throws std::runtime_error on type mismatch
    double asDouble() const;
    long long asInt() const;                     // integral numbers only
    unsigned long long asUInt() const;           // integral, non-negative numbers only
    const std::string& asString() const;
    const std::vector<Value>& items() const;
    const std::vector<std::pair<std::string, Value>>& members() const;

    bool has(const std::string& key) const;
    const Value* find(const std::string& key) const;
    const Value& at(const std::string& key) const;     // throws if missing

    Value& push(Value v);                        // arrays
    Value& set(const std::string& key, Value v); // objects (replaces an existing key)

    std::string dump() const;                    // compact, ASCII only (non-ASCII escaped)

private:
    Type type_ = Type::Null;
    bool bool_ = false;
    std::string text_;                           // number source text or string contents
    std::vector<Value> items_;
    std::vector<std::pair<std::string, Value>> members_;
    void dumpTo(std::string& out) const;
    friend class Parser;
};

// Parses exactly one JSON value (surrounding whitespace allowed). Returns false with a message
// on any error; `out` is untouched then.
bool parse(const std::string& text, Value& out, std::string* error = nullptr, int maxDepth = 16);

}  // namespace json
