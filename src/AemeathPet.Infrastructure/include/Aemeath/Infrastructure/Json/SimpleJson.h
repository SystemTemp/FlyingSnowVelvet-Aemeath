#pragma once

#include <cctype>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace Aemeath::Infrastructure::Json {

class Value {
public:
    using Array = std::vector<Value>;
    using Object = std::map<std::string, Value>;
    using Storage = std::variant<std::nullptr_t, bool, double, std::string, Array, Object>;

    Value() : v(nullptr) {}
    Value(std::nullptr_t) : v(nullptr) {}
    Value(bool x) : v(x) {}
    Value(double x) : v(x) {}
    Value(int x) : v(static_cast<double>(x)) {}
    Value(unsigned int x) : v(static_cast<double>(x)) {}
    Value(std::int64_t x) : v(static_cast<double>(x)) {}
    Value(std::string x) : v(std::move(x)) {}
    Value(const char* x) : v(std::string(x ? x : "")) {}
    Value(Array x) : v(std::move(x)) {}
    Value(Object x) : v(std::move(x)) {}

    bool IsNull() const noexcept { return std::holds_alternative<std::nullptr_t>(v); }
    bool IsObject() const noexcept { return std::holds_alternative<Object>(v); }
    bool IsArray() const noexcept { return std::holds_alternative<Array>(v); }
    bool IsString() const noexcept { return std::holds_alternative<std::string>(v); }
    bool IsNumber() const noexcept { return std::holds_alternative<double>(v); }
    bool IsBool() const noexcept { return std::holds_alternative<bool>(v); }

    const Object& AsObject() const { return std::get<Object>(v); }
    Object& AsObject() { return std::get<Object>(v); }
    const Array& AsArray() const { return std::get<Array>(v); }
    Array& AsArray() { return std::get<Array>(v); }
    const std::string& AsString() const { return std::get<std::string>(v); }
    double AsNumber() const { return std::get<double>(v); }
    bool AsBool() const { return std::get<bool>(v); }

    const Value* Find(std::string_view key) const noexcept {
        if (!IsObject()) return nullptr;
        const auto& obj = AsObject();
        const auto it = obj.find(std::string(key));
        return it == obj.end() ? nullptr : &it->second;
    }

    bool Contains(std::string_view key) const noexcept { return Find(key) != nullptr; }

    void Set(std::string key, Value value) {
        if (!IsObject()) v = Object{};
        std::get<Object>(v)[std::move(key)] = std::move(value);
    }

    void Push(Value value) {
        if (!IsArray()) v = Array{};
        std::get<Array>(v).push_back(std::move(value));
    }

    std::size_t Size() const noexcept {
        if (IsArray()) return AsArray().size();
        if (IsObject()) return AsObject().size();
        if (IsString()) return AsString().size();
        return 0;
    }

    Storage v;
};

Value Parse(std::string_view text);
std::string Stringify(const Value& value);

inline std::string String(const Value& v, std::string_view k, std::string d = {}) {
    const auto* p = v.Find(k);
    return p != nullptr && p->IsString() ? p->AsString() : std::move(d);
}
inline std::int64_t Int(const Value& v, std::string_view k, std::int64_t d = 0) {
    const auto* p = v.Find(k);
    return p != nullptr && p->IsNumber() ? static_cast<std::int64_t>(p->AsNumber()) : d;
}
inline double Number(const Value& v, std::string_view k, double d = 0.0) {
    const auto* p = v.Find(k);
    return p != nullptr && p->IsNumber() ? p->AsNumber() : d;
}
inline bool Bool(const Value& v, std::string_view k, bool d = false) {
    const auto* p = v.Find(k);
    return p != nullptr && p->IsBool() ? p->AsBool() : d;
}

} // namespace Aemeath::Infrastructure::Json
