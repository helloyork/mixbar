#include "core/language.h"

#include <windows.h>

#include <atomic>

namespace mixbar {

namespace {

std::atomic<Language> g_language{Language::English};

}  // namespace

LanguageChoice ParseLanguageChoice(std::wstring_view text) {
    // Written by hand as often as not: "EN" and "zh-cn" are what was meant.
    const auto is = [text](std::wstring_view name) {
        return text.size() == name.size() && CompareStringOrdinal(text.data(), static_cast<int>(text.size()), name.data(),
                                                                  static_cast<int>(name.size()), TRUE) == CSTR_EQUAL;
    };
    if (is(L"en")) return LanguageChoice::English;
    if (is(L"zh-CN")) return LanguageChoice::Chinese;
    return LanguageChoice::Auto;
}

const wchar_t* LanguageChoiceText(LanguageChoice choice) {
    switch (choice) {
    case LanguageChoice::English: return L"en";
    case LanguageChoice::Chinese: return L"zh-CN";
    case LanguageChoice::Auto: break;
    }
    return L"auto";
}

LanguageChoice ReadLanguageChoice(const json::Value& settings) {
    return ParseLanguageChoice(settings[L"language"].AsString());
}

Language Resolve(LanguageChoice choice, std::wstring_view display) {
    switch (choice) {
    case LanguageChoice::English: return Language::English;
    case LanguageChoice::Chinese: return Language::Chinese;
    case LanguageChoice::Auto: break;
    }
    // "zh", "zh-CN", "zh-Hans-CN", "zh-TW": Chinese of any kind is read best in the Chinese there is.
    const bool chinese = display.size() >= 2 && (display[0] == L'z' || display[0] == L'Z') && (display[1] == L'h' || display[1] == L'H') &&
                         (display.size() == 2 || display[2] == L'-' || display[2] == L'_');
    return chinese ? Language::Chinese : Language::English;
}

std::wstring DisplayLanguage() {
    ULONG count = 0, size = 0;
    if (!GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &size) || !size) return {};
    std::wstring all(size, L'\0');
    if (!GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, all.data(), &size)) return {};
    return all.substr(0, all.find(L'\0'));  // a list of names, each ending in a null; the display language comes first
}

Language CurrentLanguage() {
    return g_language.load(std::memory_order_relaxed);
}

void SetLanguage(Language language) {
    g_language.store(language, std::memory_order_relaxed);
}

Language LanguageArgument(const std::vector<std::wstring>& args) {
    for (size_t i = 0; i + 1 < args.size(); ++i)
        if (args[i] == L"--lang") return ParseLanguageChoice(args[i + 1]) == LanguageChoice::Chinese ? Language::Chinese : Language::English;
    return Language::English;
}

}  // namespace mixbar
