// Which of its two languages Mixbar speaks: English, which is the reference, or Simplified Chinese.
//
// settings.json chooses with "language": "auto" (the default), "en" or "zh-CN". Auto follows the Windows display
// language: Chinese when that is Chinese of any kind, English otherwise. What the user reads comes from the table in
// core/tr.h, in the language set here; the log stays English.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "core/json.h"

namespace mixbar {

enum class Language { English, Chinese };

// What the user has chosen, as settings.json keeps it.
enum class LanguageChoice { Auto, English, Chinese };

// From the text in settings.json. Anything else, such as a language a later version knows, is Auto: the file is not
// changed for it.
LanguageChoice ParseLanguageChoice(std::wstring_view text);
// The text settings.json keeps for it: "auto", "en", "zh-CN".
const wchar_t* LanguageChoiceText(LanguageChoice choice);
// settings.json's "language", from the root of the file; Auto when it is missing or not a string.
LanguageChoice ReadLanguageChoice(const json::Value& settings);

// The language spoken for a choice, on a computer whose display language is `display` ("zh-CN", "en-US", "zh-Hant-TW").
Language Resolve(LanguageChoice choice, std::wstring_view display);
// The user's Windows display language: the first of GetUserPreferredUILanguages, such as "en-US". Empty if Windows
// does not say.
std::wstring DisplayLanguage();

// The language everything is said in from now on. English until it is set. From any thread.
Language CurrentLanguage();
void SetLanguage(Language language);

// While it lives, everything is said in this language; then in the one before. For tests and the pictures of the check
// modes.
class SpeakingIn {
public:
    explicit SpeakingIn(Language language) : before_(CurrentLanguage()) { SetLanguage(language); }
    ~SpeakingIn() { SetLanguage(before_); }
    SpeakingIn(const SpeakingIn&) = delete;
    SpeakingIn& operator=(const SpeakingIn&) = delete;

private:
    const Language before_;
};

// Made-up data for the check modes and their pictures (track titles, names of apps), in the language of the moment. What
// Mixbar itself says is in the table of core/tr.h, never here.
inline const wchar_t* Sample(const wchar_t* english, const wchar_t* chinese) {
    return CurrentLanguage() == Language::Chinese ? chinese : english;
}

// --lang en|zh-CN of the check modes, among the arguments; English when it is not there or makes no sense.
Language LanguageArgument(const std::vector<std::wstring>& args);

}  // namespace mixbar
