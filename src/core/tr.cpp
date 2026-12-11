#include "core/tr.h"

#include <array>
#include <cwctype>

namespace mixbar {

namespace {

constexpr size_t kCount = static_cast<size_t>(Str::Count);

struct Texts {
    std::array<std::wstring, kCount> english, chinese;
};

const Texts& All() {
    static const Texts texts = [] {
        Texts t;
        size_t i = 0;
#define MIXBAR_STR(id, english_, chinese_) \
    t.english[i] = english_;               \
    t.chinese[i] = chinese_;               \
    ++i;
#include "core/strings.inc"
#undef MIXBAR_STR
        return t;
    }();
    return texts;
}

constexpr const wchar_t* kNames[] = {
#define MIXBAR_STR(id, english, chinese) L## #id,
#include "core/strings.inc"
#undef MIXBAR_STR
};

// What is written with Chinese characters, the ideographs, not the punctuation that goes with them: 「」 are not where a
// space goes.
bool Han(wchar_t c) {
    return (c >= 0x4E00 && c <= 0x9FFF) || (c >= 0x3400 && c <= 0x4DBF) || (c >= 0xF900 && c <= 0xFAFF);
}

// A Latin letter or a digit, or anything else of the Western alphabets, which takes a space beside a Chinese character.
bool Western(wchar_t c) {
    return c < 0x2E80 && !std::iswspace(c);
}

}  // namespace

const std::wstring& TrIn(Language language, Str id) {
    const size_t i = static_cast<size_t>(id) < kCount ? static_cast<size_t>(id) : 0;
    return language == Language::Chinese ? All().chinese[i] : All().english[i];
}

const std::wstring& Tr(Str id) {
    return TrIn(CurrentLanguage(), id);
}

const wchar_t* NameOf(Str id) {
    return static_cast<size_t>(id) < kCount ? kNames[static_cast<size_t>(id)] : L"";
}

std::wstring Fill(std::wstring_view text, std::initializer_list<std::wstring> pieces, Language language) {
    std::wstring out;
    out.reserve(text.size() + 32);
    for (size_t i = 0; i < text.size(); ++i) {
        const size_t close = text[i] == L'{' ? text.find(L'}', i) : std::wstring_view::npos;
        size_t n = 0;
        bool digits = close != std::wstring_view::npos && close > i + 1;
        for (size_t j = i + 1; digits && j < close; ++j) {
            if (text[j] < L'0' || text[j] > L'9') digits = false;
            else n = n * 10 + (text[j] - L'0');
        }
        if (!digits || n >= pieces.size()) {
            out += text[i];
            continue;
        }
        const std::wstring& piece = pieces.begin()[n];
        const bool chinese = language == Language::Chinese && !piece.empty();
        if (chinese && i > 0 && Han(text[i - 1]) && Western(piece.front())) out += L' ';
        out += piece;
        if (chinese && close + 1 < text.size() && Han(text[close + 1]) && Western(piece.back())) out += L' ';
        i = close;
    }
    return out;
}

}  // namespace mixbar
