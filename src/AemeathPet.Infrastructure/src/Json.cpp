#include "Aemeath/Infrastructure/Json/SimpleJson.h"

#include <charconv>
#include <cmath>
#include <cstdio>

namespace Aemeath::Infrastructure::Json {
namespace {

constexpr int kMaxDepth = 256;

void AppendUtf8(std::string& out, std::uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

class Parser final {
public:
    explicit Parser(std::string_view input) : s_(input) {}

    Value Parse() {
        ws();
        if (s_.size() >= 3 && s_.substr(0, 3) == "\xEF\xBB\xBF") {
            p_ += 3;
            ws();
        }
        Value result = ValueImpl(0);
        ws();
        if (p_ != s_.size()) throw std::runtime_error("JSON trailing characters");
        return result;
    }

private:
    std::string_view s_;
    std::size_t p_ { 0 };

    void ws() {
        while (p_ < s_.size()) {
            const char c = s_[p_];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') ++p_;
            else break;
        }
    }

    char get() {
        if (p_ >= s_.size()) throw std::runtime_error("unexpected end of JSON");
        return s_[p_++];
    }

    void expect(char c) {
        ws();
        if (get() != c) throw std::runtime_error("unexpected character in JSON");
    }

    std::uint32_t Hex4() {
        if (p_ + 4 > s_.size()) throw std::runtime_error("incomplete unicode escape");
        std::uint32_t value = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = s_[p_++];
            value <<= 4;
            if (c >= '0' && c <= '9') value |= static_cast<std::uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') value |= static_cast<std::uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') value |= static_cast<std::uint32_t>(c - 'A' + 10);
            else throw std::runtime_error("invalid hex digit in unicode escape");
        }
        return value;
    }

    std::string Str() {
        expect('"');
        std::string out;
        while (true) {
            const char c = get();
            if (c == '"') return out;
            if (static_cast<unsigned char>(c) < 0x20) {
                throw std::runtime_error("unescaped control character in JSON string");
            }
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            const char esc = get();
            switch (esc) {
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
                const std::uint32_t first = Hex4();
                if (first >= 0xD800 && first <= 0xDBFF) {
                    if (p_ + 2 > s_.size() || s_[p_] != '\\' || s_[p_ + 1] != 'u') {
                        throw std::runtime_error("missing low surrogate");
                    }
                    p_ += 2;
                    const std::uint32_t second = Hex4();
                    if (second < 0xDC00 || second > 0xDFFF) {
                        throw std::runtime_error("invalid low surrogate");
                    }
                    const std::uint32_t cp =
                        0x10000u + ((first - 0xD800u) << 10u) + (second - 0xDC00u);
                    AppendUtf8(out, cp);
                } else if (first >= 0xDC00 && first <= 0xDFFF) {
                    throw std::runtime_error("unexpected low surrogate");
                } else {
                    AppendUtf8(out, first);
                }
                break;
            }
            default:
                throw std::runtime_error("unsupported JSON escape");
            }
        }
    }

    Value Number() {
        ws();
        const std::size_t start = p_;
        if (p_ < s_.size() && s_[p_] == '-') ++p_;
        if (p_ >= s_.size()) throw std::runtime_error("invalid number");
        if (s_[p_] == '0') {
            ++p_;
        } else if (s_[p_] >= '1' && s_[p_] <= '9') {
            while (p_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[p_]))) ++p_;
        } else {
            throw std::runtime_error("invalid number format");
        }
        if (p_ < s_.size() && s_[p_] == '.') {
            ++p_;
            if (p_ >= s_.size() || !std::isdigit(static_cast<unsigned char>(s_[p_]))) {
                throw std::runtime_error("invalid fraction");
            }
            while (p_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[p_]))) ++p_;
        }
        if (p_ < s_.size() && (s_[p_] == 'e' || s_[p_] == 'E')) {
            ++p_;
            if (p_ < s_.size() && (s_[p_] == '+' || s_[p_] == '-')) ++p_;
            if (p_ >= s_.size() || !std::isdigit(static_cast<unsigned char>(s_[p_]))) {
                throw std::runtime_error("invalid exponent");
            }
            while (p_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[p_]))) ++p_;
        }
        const std::string token(s_.substr(start, p_ - start));
        double n = 0.0;
        const auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), n);
        if (ec != std::errc{} || ptr != token.data() + token.size() || !std::isfinite(n)) {
            throw std::runtime_error("number out of range");
        }
        return Value(n);
    }

    Value ValueImpl(int depth) {
        if (depth > kMaxDepth) throw std::runtime_error("JSON nesting too deep");
        ws();
        if (p_ >= s_.size()) throw std::runtime_error("empty JSON value");
        const char c = s_[p_];
        if (c == '{') {
            ++p_;
            Value::Object o;
            ws();
            if (p_ < s_.size() && s_[p_] == '}') { ++p_; return o; }
            while (true) {
                ws();
                std::string key = Str();
                expect(':');
                o[std::move(key)] = ValueImpl(depth + 1);
                ws();
                const char sep = get();
                if (sep == '}') break;
                if (sep != ',') throw std::runtime_error("invalid object separator");
            }
            return o;
        }
        if (c == '[') {
            ++p_;
            Value::Array a;
            ws();
            if (p_ < s_.size() && s_[p_] == ']') { ++p_; return a; }
            while (true) {
                a.push_back(ValueImpl(depth + 1));
                ws();
                const char sep = get();
                if (sep == ']') break;
                if (sep != ',') throw std::runtime_error("invalid array separator");
            }
            return a;
        }
        if (c == '"') return Str();
        if (s_.substr(p_, 4) == "true") { p_ += 4; return true; }
        if (s_.substr(p_, 5) == "false") { p_ += 5; return false; }
        if (s_.substr(p_, 4) == "null") { p_ += 4; return nullptr; }
        return Number();
    }
};

void EscapeInto(std::string& out, std::string_view text) {
    out.push_back('"');
    for (unsigned char c : text) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                char buf[8]{};
                std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                out += buf;
            } else {
                out.push_back(static_cast<char>(c));
            }
        }
    }
    out.push_back('"');
}

void WriteInto(std::string& out, const Value& value) {
    if (value.IsNull()) { out += "null"; return; }
    if (value.IsBool()) { out += value.AsBool() ? "true" : "false"; return; }
    if (value.IsNumber()) {
        const double n = value.AsNumber();
        if (!std::isfinite(n)) { out += "null"; return; }
        char buf[32]{};
        const auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), n);
        if (ec == std::errc{}) out.append(buf, ptr);
        else out += "0";
        return;
    }
    if (value.IsString()) { EscapeInto(out, value.AsString()); return; }
    if (value.IsArray()) {
        out.push_back('[');
        bool first = true;
        for (const auto& item : value.AsArray()) {
            if (!first) out.push_back(',');
            first = false;
            WriteInto(out, item);
        }
        out.push_back(']');
        return;
    }
    out.push_back('{');
    bool first = true;
    for (const auto& [k, v] : value.AsObject()) {
        if (!first) out.push_back(',');
        first = false;
        EscapeInto(out, k);
        out.push_back(':');
        WriteInto(out, v);
    }
    out.push_back('}');
}

} // namespace

Value Parse(std::string_view text) { return Parser(text).Parse(); }

std::string Stringify(const Value& value) {
    std::string out;
    out.reserve(256);
    WriteInto(out, value);
    return out;
}

} // namespace Aemeath::Infrastructure::Json
