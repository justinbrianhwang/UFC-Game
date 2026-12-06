#include "MiniJson.h"
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace json {
namespace {
[[noreturn]] void fail(const std::string& message) { throw std::runtime_error(message); }

bool validNumberText(const std::string& t, bool* integral) {
    std::size_t i = 0;
    if (i < t.size() && t[i] == '-') ++i;
    if (i >= t.size()) return false;
    if (t[i] == '0') ++i;
    else if (t[i] >= '1' && t[i] <= '9') { while (i < t.size() && t[i] >= '0' && t[i] <= '9') ++i; }
    else return false;
    bool isInt = true;
    if (i < t.size() && t[i] == '.') {
        isInt = false; ++i; std::size_t d = 0;
        while (i < t.size() && t[i] >= '0' && t[i] <= '9') { ++i; ++d; }
        if (!d) return false;
    }
    if (i < t.size() && (t[i] == 'e' || t[i] == 'E')) {
        isInt = false; ++i;
        if (i < t.size() && (t[i] == '+' || t[i] == '-')) ++i;
        std::size_t d = 0;
        while (i < t.size() && t[i] >= '0' && t[i] <= '9') { ++i; ++d; }
        if (!d) return false;
    }
    if (integral) *integral = isInt;
    return i == t.size();
}

void appendUtf8(std::string& out, std::uint32_t cp) {
    if (cp < 0x80) out += static_cast<char>(cp);
    else if (cp < 0x800) { out += static_cast<char>(0xC0 | (cp >> 6)); out += static_cast<char>(0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12)); out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18)); out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

// Decodes one UTF-8 sequence starting at s[i]; returns false for invalid / overlong / surrogate input.
bool decodeUtf8(const std::string& s, std::size_t& i, std::uint32_t& cp) {
    const auto c = static_cast<unsigned char>(s[i]);
    int extra; std::uint32_t min;
    if (c < 0x80) { cp = c; ++i; return true; }
    if ((c & 0xE0) == 0xC0) { extra = 1; cp = c & 0x1F; min = 0x80; }
    else if ((c & 0xF0) == 0xE0) { extra = 2; cp = c & 0x0F; min = 0x800; }
    else if ((c & 0xF8) == 0xF0) { extra = 3; cp = c & 0x07; min = 0x10000; }
    else return false;
    if (i + extra >= s.size()) return false;
    for (int k = 1; k <= extra; ++k) {
        const auto d = static_cast<unsigned char>(s[i + k]);
        if ((d & 0xC0) != 0x80) return false;
        cp = (cp << 6) | (d & 0x3F);
    }
    if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
    i += extra + 1; return true;
}

void appendEscaped(std::string& out, const std::string& s) {
    out += '"';
    std::size_t i = 0;
    char buf[16];
    while (i < s.size()) {
        std::uint32_t cp;
        if (!decodeUtf8(s, i, cp)) fail("String is not valid UTF-8");
        switch (cp) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (cp < 0x20 || (cp >= 0x7F && cp < 0x10000)) { std::snprintf(buf, sizeof buf, "\\u%04x", cp); out += buf; }
                else if (cp >= 0x10000) {
                    const std::uint32_t v = cp - 0x10000;
                    std::snprintf(buf, sizeof buf, "\\u%04x\\u%04x", 0xD800 + (v >> 10), 0xDC00 + (v & 0x3FF)); out += buf;
                } else out += static_cast<char>(cp);
        }
    }
    out += '"';
}
}  // namespace

class Parser {
public:
    Parser(const std::string& t, int maxDepth) : t_(t), maxDepth_(maxDepth) {}
    Value parseDocument() {
        ws(); Value v = value(0); ws();
        if (p_ != t_.size()) fail("Trailing data after JSON value");
        return v;
    }
private:
    const std::string& t_;
    std::size_t p_ = 0;
    int maxDepth_;
    void ws() { while (p_ < t_.size() && (t_[p_] == ' ' || t_[p_] == '\t' || t_[p_] == '\n' || t_[p_] == '\r')) ++p_; }
    bool literal(const char* word) {
        std::size_t n = std::char_traits<char>::length(word);
        if (t_.compare(p_, n, word) == 0) { p_ += n; return true; }
        return false;
    }
    Value value(int depth) {
        if (depth > maxDepth_) fail("JSON nested too deeply");
        if (p_ >= t_.size()) fail("Unexpected end of JSON");
        const char c = t_[p_];
        if (c == '{') return object(depth);
        if (c == '[') return array(depth);
        if (c == '"') return Value::string(str());
        if (literal("true")) return Value::boolean(true);
        if (literal("false")) return Value::boolean(false);
        if (literal("null")) return Value();
        if (c == '-' || (c >= '0' && c <= '9')) {
            std::size_t s = p_;
            while (p_ < t_.size() && (std::isdigit(static_cast<unsigned char>(t_[p_])) || t_[p_] == '-' || t_[p_] == '+' ||
                                      t_[p_] == '.' || t_[p_] == 'e' || t_[p_] == 'E')) ++p_;
            Value v; v.type_ = Value::Type::Number; v.text_ = t_.substr(s, p_ - s);
            if (!validNumberText(v.text_, nullptr)) fail("Invalid number");
            return v;
        }
        fail("Unexpected character in JSON");
    }
    unsigned hex4() {
        if (p_ + 4 > t_.size()) fail("Truncated \\u escape");
        unsigned v = 0;
        for (int k = 0; k < 4; ++k) {
            const char h = t_[p_++]; v <<= 4;
            if (h >= '0' && h <= '9') v |= h - '0';
            else if (h >= 'a' && h <= 'f') v |= h - 'a' + 10;
            else if (h >= 'A' && h <= 'F') v |= h - 'A' + 10;
            else fail("Invalid \\u escape");
        }
        return v;
    }
    std::string str() {
        ++p_;   // opening quote
        std::string out;
        while (true) {
            if (p_ >= t_.size()) fail("Unterminated string");
            const auto c = static_cast<unsigned char>(t_[p_]);
            if (c == '"') { ++p_; return out; }
            if (c < 0x20) fail("Control character in string");
            if (c == '\\') {
                ++p_; if (p_ >= t_.size()) fail("Unterminated escape");
                const char e = t_[p_++];
                switch (e) {
                    case '"': out += '"'; break;  case '\\': out += '\\'; break; case '/': out += '/'; break;
                    case 'b': out += '\b'; break; case 'f': out += '\f'; break;  case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break; case 't': out += '\t'; break;
                    case 'u': {
                        std::uint32_t cp = hex4();
                        if (cp >= 0xD800 && cp <= 0xDBFF) {
                            if (t_.compare(p_, 2, "\\u") != 0) fail("Unpaired surrogate");
                            p_ += 2; const unsigned lo = hex4();
                            if (lo < 0xDC00 || lo > 0xDFFF) fail("Unpaired surrogate");
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        } else if (cp >= 0xDC00 && cp <= 0xDFFF) fail("Unpaired surrogate");
                        appendUtf8(out, cp); break;
                    }
                    default: fail("Invalid escape");
                }
                continue;
            }
            std::size_t i = p_; std::uint32_t cp;
            if (!decodeUtf8(t_, i, cp)) fail("Invalid UTF-8 in string");
            out.append(t_, p_, i - p_); p_ = i;
        }
    }
    Value array(int depth) {
        ++p_; Value v = Value::array(); ws();
        if (p_ < t_.size() && t_[p_] == ']') { ++p_; return v; }
        while (true) {
            ws(); v.items_.push_back(value(depth + 1)); ws();
            if (p_ >= t_.size()) fail("Unterminated array");
            if (t_[p_] == ',') { ++p_; continue; }
            if (t_[p_] == ']') { ++p_; return v; }
            fail("Expected , or ] in array");
        }
    }
    Value object(int depth) {
        ++p_; Value v = Value::object(); ws();
        if (p_ < t_.size() && t_[p_] == '}') { ++p_; return v; }
        while (true) {
            ws();
            if (p_ >= t_.size() || t_[p_] != '"') fail("Expected string key");
            std::string key = str(); ws();
            if (p_ >= t_.size() || t_[p_] != ':') fail("Expected : after key");
            ++p_; ws();
            if (v.has(key)) fail("Duplicate key: " + key);
            v.members_.emplace_back(std::move(key), value(depth + 1)); ws();
            if (p_ >= t_.size()) fail("Unterminated object");
            if (t_[p_] == ',') { ++p_; continue; }
            if (t_[p_] == '}') { ++p_; return v; }
            fail("Expected , or } in object");
        }
    }
};

Value Value::boolean(bool b) { Value v; v.type_ = Type::Bool; v.bool_ = b; return v; }
Value Value::number(double d) {
    if (!std::isfinite(d)) fail("JSON numbers must be finite");
    std::ostringstream s; s.imbue(std::locale::classic()); s.precision(17); s << d;
    Value v; v.type_ = Type::Number; v.text_ = s.str(); return v;
}
Value Value::number32(float f) {
    if (!std::isfinite(f)) fail("JSON numbers must be finite");
    std::ostringstream s; s.imbue(std::locale::classic()); s.precision(9); s << f;
    Value v; v.type_ = Type::Number; v.text_ = s.str();
    if (v.text_ == "-0") v.text_ = "-0.0";       // keep the sign and stay valid JSON
    return v;
}
Value Value::integer(long long i) { Value v; v.type_ = Type::Number; v.text_ = std::to_string(i); return v; }
Value Value::unsignedInteger(unsigned long long u) { Value v; v.type_ = Type::Number; v.text_ = std::to_string(u); return v; }
Value Value::string(std::string s) { Value v; v.type_ = Type::String; v.text_ = std::move(s); return v; }
Value Value::array() { Value v; v.type_ = Type::Array; return v; }
Value Value::object() { Value v; v.type_ = Type::Object; return v; }

bool Value::asBool() const { if (type_ != Type::Bool) fail("Expected a boolean"); return bool_; }
double Value::asDouble() const {
    if (type_ != Type::Number) fail("Expected a number");
    std::istringstream s(text_); s.imbue(std::locale::classic()); double d = 0;
    if (!(s >> d) || !std::isfinite(d)) fail("Number out of range");
    return d;
}
long long Value::asInt() const {
    bool integral = false;
    if (type_ != Type::Number || !validNumberText(text_, &integral) || !integral) fail("Expected an integer");
    errno = 0; char* end = nullptr; const long long v = std::strtoll(text_.c_str(), &end, 10);
    if (errno == ERANGE || *end) fail("Integer out of range");
    return v;
}
unsigned long long Value::asUInt() const {
    bool integral = false;
    if (type_ != Type::Number || !validNumberText(text_, &integral) || !integral || text_[0] == '-')
        fail("Expected a non-negative integer");
    errno = 0; char* end = nullptr; const unsigned long long v = std::strtoull(text_.c_str(), &end, 10);
    if (errno == ERANGE || *end) fail("Integer out of range");
    return v;
}
const std::string& Value::asString() const { if (type_ != Type::String) fail("Expected a string"); return text_; }
const std::vector<Value>& Value::items() const { if (type_ != Type::Array) fail("Expected an array"); return items_; }
const std::vector<std::pair<std::string, Value>>& Value::members() const {
    if (type_ != Type::Object) fail("Expected an object"); return members_;
}
bool Value::has(const std::string& key) const { return find(key) != nullptr; }
const Value* Value::find(const std::string& key) const {
    if (type_ != Type::Object) return nullptr;
    for (const auto& m : members_) if (m.first == key) return &m.second;
    return nullptr;
}
const Value& Value::at(const std::string& key) const {
    const Value* v = find(key);
    if (!v) fail("Missing field: " + key);
    return *v;
}
Value& Value::push(Value v) { if (type_ != Type::Array) fail("Not an array"); items_.push_back(std::move(v)); return items_.back(); }
Value& Value::set(const std::string& key, Value v) {
    if (type_ != Type::Object) fail("Not an object");
    for (auto& m : members_) if (m.first == key) { m.second = std::move(v); return m.second; }
    members_.emplace_back(key, std::move(v)); return members_.back().second;
}
void Value::dumpTo(std::string& out) const {
    switch (type_) {
        case Type::Null: out += "null"; break;
        case Type::Bool: out += bool_ ? "true" : "false"; break;
        case Type::Number: out += text_; break;
        case Type::String: appendEscaped(out, text_); break;
        case Type::Array:
            out += '[';
            for (std::size_t i = 0; i < items_.size(); ++i) { if (i) out += ','; items_[i].dumpTo(out); }
            out += ']'; break;
        case Type::Object:
            out += '{';
            for (std::size_t i = 0; i < members_.size(); ++i) {
                if (i) out += ',';
                appendEscaped(out, members_[i].first); out += ':'; members_[i].second.dumpTo(out);
            }
            out += '}'; break;
    }
}
std::string Value::dump() const { std::string out; dumpTo(out); return out; }

bool parse(const std::string& text, Value& out, std::string* error, int maxDepth) {
    try {
        Parser p(text, maxDepth); Value v = p.parseDocument();
        out = std::move(v); if (error) error->clear(); return true;
    } catch (const std::exception& e) { if (error) *error = e.what(); return false; }
}

}  // namespace json
