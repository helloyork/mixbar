// JSON, for the files Mixbar keeps: settings, layouts, styles people export.
//
// Objects keep the order their members were added in, so a file edited by hand comes back in the
// order its owner left it. Reading is strict, with a limit on nesting, because exported styles
// come from other people.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mixbar::json {

class Value {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };
    using Member = std::pair<std::wstring, Value>;

    Value() = default;
    Value(bool b) : type_(Type::Bool), bool_(b) {}
    Value(int n) : type_(Type::Number), number_(n) {}
    Value(double n) : type_(Type::Number), number_(n) {}
    Value(float n) : Value(static_cast<double>(n)) {}
    Value(std::wstring s) : type_(Type::String), string_(std::move(s)) {}
    Value(const wchar_t* s) : type_(Type::String), string_(s) {}
    static Value Array() { return Value(Type::Array); }
    static Value Object() { return Value(Type::Object); }

    Type type() const { return type_; }
    bool IsNull() const { return type_ == Type::Null; }
    bool IsArray() const { return type_ == Type::Array; }
    bool IsObject() const { return type_ == Type::Object; }

    // The value as the type asked for, or `fallback` when it is something else: a file with one
    // wrong entry still gives everything else in it.
    bool AsBool(bool fallback = false) const { return type_ == Type::Bool ? bool_ : fallback; }
    double AsNumber(double fallback = 0) const { return type_ == Type::Number ? number_ : fallback; }
    int AsInt(int fallback = 0) const;  // also `fallback` when the number does not fit an int
    std::wstring AsString(const std::wstring& fallback = {}) const { return type_ == Type::String ? string_ : fallback; }

    // Arrays. Append turns a null value into an array; anything else that is not one is replaced.
    const std::vector<Value>& Items() const { return items_; }
    Value& Append(Value v);

    // Objects. Find returns null when there is no such member or this is not an object.
    const std::vector<Member>& Members() const { return members_; }
    const Value* Find(std::wstring_view key) const;
    // A missing member reads as null, so lookups chain: v[L"a"][L"b"].AsInt(3).
    const Value& operator[](std::wstring_view key) const;
    // Adds or replaces a member. A value that is not an object becomes an empty one first.
    Value& Set(std::wstring_view key, Value v);
    // The member, added as null if it is missing.
    Value& At(std::wstring_view key);
    void Remove(std::wstring_view key);

private:
    explicit Value(Type t) : type_(t) {}

    Type type_ = Type::Null;
    bool bool_ = false;
    double number_ = 0;
    std::wstring string_;
    std::vector<Value> items_;
    std::vector<Member> members_;
};

// What is wrong with a text, and what could be read of it all the same.
struct Failure {
    int line = 0;
    std::wstring why;
    // Everything before the place. Objects and lists that were open there have what they had until then.
    Value before;
};

// Reads UTF-8, with or without a byte order mark.
std::optional<Value> Parse(std::string_view utf8, Failure* failure = nullptr);

// UTF-8, indented by two spaces, ending in a newline.
std::string Dump(const Value& v);

}  // namespace mixbar::json
