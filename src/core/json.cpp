#include "core/json.h"

#include <windows.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>

namespace mixbar::json {

namespace {

constexpr int kMaxDepth = 64;

std::wstring Widen(std::string_view s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    if (n) MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string Narrow(std::wstring_view w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

class Reader {
public:
    explicit Reader(std::string_view text) : s_(text) {}

    std::optional<Value> Document(Failure* failure) {
        Value v;
        bool ok = Any(&v, 0);
        if (ok) {
            Space();
            if (at_ != s_.size()) ok = Fail(L"there is something after the end");
        }
        if (ok) return v;
        if (failure) {
            failure->line = 1 + static_cast<int>(std::count(s_.begin(), s_.begin() + std::min(at_, s_.size()), '\n'));
            failure->why = why_;
            failure->before = std::move(v);
        }
        return std::nullopt;
    }

private:
    bool Fail(const wchar_t* why) {
        if (why_.empty()) why_ = why;
        return false;
    }
    char Peek() const { return at_ < s_.size() ? s_[at_] : '\0'; }
    void Space() {
        while (at_ < s_.size() && (s_[at_] == ' ' || s_[at_] == '\t' || s_[at_] == '\n' || s_[at_] == '\r')) ++at_;
    }
    // Whether a member or an item is kept when something is wrong in it or after it. A number at the very end of a
    // text that was cut off may have had more digits.
    bool Keeps(const Value& v, bool read) const {
        if (!read) return v.IsObject() || v.IsArray();
        return at_ < s_.size() || v.type() != Value::Type::Number;
    }
    bool Word(std::string_view w) {
        if (s_.substr(at_, w.size()) != w) return Fail(L"not a value");
        at_ += w.size();
        return true;
    }

    bool Any(Value* out, int depth) {
        if (depth > kMaxDepth) return Fail(L"nested too deeply");
        Space();
        switch (Peek()) {
        case '{': return ReadObject(out, depth);
        case '[': return ReadArray(out, depth);
        case '"': {
            std::wstring s;
            if (!String(&s)) return false;
            *out = Value(std::move(s));
            return true;
        }
        case 't': *out = Value(true); return Word("true");
        case 'f': *out = Value(false); return Word("false");
        case 'n': *out = Value(); return Word("null");
        default: return Number(out);
        }
    }

    bool ReadObject(Value* out, int depth) {
        *out = Value::Object();
        ++at_;
        Space();
        if (Peek() == '}') return ++at_, true;
        for (;;) {
            Space();
            std::wstring key;
            if (Peek() != '"') return Fail(L"expected a member name in quotes");
            if (!String(&key)) return false;
            Space();
            if (Peek() != ':') return Fail(L"expected ':' after a member name");
            ++at_;
            Value v;
            const bool read = Any(&v, depth + 1);
            if (Keeps(v, read)) out->Set(key, std::move(v));
            if (!read) return false;
            Space();
            const char c = Peek();
            if (c != ',' && c != '}') return Fail(L"expected ',' or '}'");
            ++at_;
            if (c == '}') return true;
        }
    }

    bool ReadArray(Value* out, int depth) {
        *out = Value::Array();
        ++at_;
        Space();
        if (Peek() == ']') return ++at_, true;
        for (;;) {
            Value v;
            const bool read = Any(&v, depth + 1);
            if (Keeps(v, read)) out->Append(std::move(v));
            if (!read) return false;
            Space();
            const char c = Peek();
            if (c != ',' && c != ']') return Fail(L"expected ',' or ']'");
            ++at_;
            if (c == ']') return true;
        }
    }

    bool Hex4(wchar_t* out) {
        if (at_ + 4 > s_.size()) return Fail(L"\\u needs four hexadecimal digits");
        unsigned v = 0;
        const auto r = std::from_chars(s_.data() + at_, s_.data() + at_ + 4, v, 16);
        if (r.ec != std::errc() || r.ptr != s_.data() + at_ + 4) return Fail(L"\\u needs four hexadecimal digits");
        at_ += 4;
        *out = static_cast<wchar_t>(v);
        return true;
    }

    bool String(std::wstring* out) {
        ++at_;
        size_t run = at_;
        const auto flush = [&] {
            if (at_ == run) return true;
            const std::wstring w = Widen(s_.substr(run, at_ - run));
            if (w.empty()) return Fail(L"not valid UTF-8");
            *out += w;
            return true;
        };
        while (at_ < s_.size()) {
            const unsigned char c = static_cast<unsigned char>(s_[at_]);
            if (c == '"') {
                if (!flush()) return false;
                ++at_;
                return true;
            }
            if (c < 0x20) return Fail(L"a line break or control character inside a string");
            if (c != '\\') {
                ++at_;
                continue;
            }
            if (!flush()) return false;
            ++at_;
            const char e = Peek();
            ++at_;
            wchar_t w = 0;
            switch (e) {
            case '"': w = L'"'; break;
            case '\\': w = L'\\'; break;
            case '/': w = L'/'; break;
            case 'b': w = L'\b'; break;
            case 'f': w = L'\f'; break;
            case 'n': w = L'\n'; break;
            case 'r': w = L'\r'; break;
            case 't': w = L'\t'; break;
            case 'u':
                if (!Hex4(&w)) return false;
                break;
            default: return Fail(L"unknown escape in a string");
            }
            *out += w;
            run = at_;
        }
        return Fail(L"a string is not closed");
    }

    bool Number(Value* out) {
        // from_chars accepts more than JSON does (inf, nan, leading zeros), so the shape is checked here.
        const size_t start = at_;
        const auto digits = [&] {
            const size_t from = at_;
            while (Peek() >= '0' && Peek() <= '9') ++at_;
            return at_ > from;
        };
        if (Peek() == '-') ++at_;
        const size_t whole = at_;
        if (!digits() || (s_[whole] == '0' && at_ > whole + 1)) return Fail(L"not a value");
        if (Peek() == '.') {
            ++at_;
            if (!digits()) return Fail(L"a number ends in its decimal point");
        }
        if (Peek() == 'e' || Peek() == 'E') {
            ++at_;
            if (Peek() == '+' || Peek() == '-') ++at_;
            if (!digits()) return Fail(L"a number has an empty exponent");
        }
        double d = 0;
        if (std::from_chars(s_.data() + start, s_.data() + at_, d).ec != std::errc())
            return Fail(L"a number is out of range");
        *out = Value(d);
        return true;
    }

    std::string_view s_;
    size_t at_ = 0;
    std::wstring why_;
};

void Quote(std::string* out, const std::wstring& s) {
    *out += '"';
    for (const char c : Narrow(s)) {
        switch (c) {
        case '"': *out += "\\\""; break;
        case '\\': *out += "\\\\"; break;
        case '\n': *out += "\\n"; break;
        case '\r': *out += "\\r"; break;
        case '\t': *out += "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                static constexpr char kHex[] = "0123456789abcdef";
                *out += "\\u00";
                *out += kHex[c >> 4];
                *out += kHex[c & 15];
            } else {
                *out += c;
            }
        }
    }
    *out += '"';
}

void Write(std::string* out, const Value& v, int depth) {
    const auto line = [&](int d) {
        *out += '\n';
        out->append(static_cast<size_t>(d) * 2, ' ');
    };
    switch (v.type()) {
    case Value::Type::Null: *out += "null"; break;
    case Value::Type::Bool: *out += v.AsBool() ? "true" : "false"; break;
    case Value::Type::Number: {
        // The shortest text that reads back as the same number. JSON has no infinities.
        char buf[32];
        const double d = v.AsNumber();
        if (!std::isfinite(d)) *out += "null";
        else out->append(buf, std::to_chars(buf, buf + sizeof(buf), d).ptr);
        break;
    }
    case Value::Type::String: Quote(out, v.AsString()); break;
    case Value::Type::Array:
        *out += '[';
        for (size_t i = 0; i < v.Items().size(); ++i) {
            if (i) *out += ',';
            line(depth + 1);
            Write(out, v.Items()[i], depth + 1);
        }
        if (!v.Items().empty()) line(depth);
        *out += ']';
        break;
    case Value::Type::Object:
        *out += '{';
        for (size_t i = 0; i < v.Members().size(); ++i) {
            if (i) *out += ',';
            line(depth + 1);
            Quote(out, v.Members()[i].first);
            *out += ": ";
            Write(out, v.Members()[i].second, depth + 1);
        }
        if (!v.Members().empty()) line(depth);
        *out += '}';
        break;
    }
}

}  // namespace

int Value::AsInt(int fallback) const {
    if (type_ != Type::Number || !(number_ >= std::numeric_limits<int>::min()) ||
        !(number_ <= std::numeric_limits<int>::max()))
        return fallback;
    return static_cast<int>(std::lround(number_));
}

Value& Value::Append(Value v) {
    if (type_ != Type::Array) *this = Array();
    items_.push_back(std::move(v));
    return items_.back();
}

const Value* Value::Find(std::wstring_view key) const {
    for (const Member& m : members_)
        if (m.first == key) return &m.second;
    return nullptr;
}

const Value& Value::operator[](std::wstring_view key) const {
    static const Value null;
    const Value* v = Find(key);
    return v ? *v : null;
}

Value& Value::At(std::wstring_view key) {
    if (type_ != Type::Object) *this = Object();
    for (Member& m : members_)
        if (m.first == key) return m.second;
    return members_.emplace_back(std::wstring(key), Value()).second;
}

Value& Value::Set(std::wstring_view key, Value v) {
    Value& slot = At(key);
    slot = std::move(v);
    return slot;
}

void Value::Remove(std::wstring_view key) {
    std::erase_if(members_, [&](const Member& m) { return m.first == key; });
}

std::optional<Value> Parse(std::string_view utf8, Failure* failure) {
    if (utf8.substr(0, 3) == "\xEF\xBB\xBF") utf8.remove_prefix(3);
    return Reader(utf8).Document(failure);
}

std::string Dump(const Value& v) {
    std::string out;
    Write(&out, v, 0);
    out += '\n';
    return out;
}

}  // namespace mixbar::json
