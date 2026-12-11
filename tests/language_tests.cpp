// The two languages: which one is spoken, the table of everything said in them, and how numbers and names go in.
#include <cwctype>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "check.h"
#include "core/json.h"
#include "core/language.h"
#include "core/tr.h"

using namespace mixbar;

namespace {

std::vector<Str> AllStrings() {
    std::vector<Str> all;
    for (size_t i = 0; i < static_cast<size_t>(Str::Count); ++i) all.push_back(static_cast<Str>(i));
    return all;
}

// {0}, {1} … in a text, as a set.
std::set<std::wstring> Placeholders(const std::wstring& text) {
    std::set<std::wstring> found;
    for (size_t at = text.find(L'{'); at != std::wstring::npos; at = text.find(L'{', at + 1)) {
        const size_t close = text.find(L'}', at);
        if (close != std::wstring::npos) found.insert(text.substr(at, close - at + 1));
    }
    return found;
}

bool Has(const std::wstring& text, const wchar_t* part) {
    return text.find(part) != std::wstring::npos;
}

bool EndsWith(const std::wstring& name, const wchar_t* end) {
    const std::wstring e = end;
    return name.size() >= e.size() && name.compare(name.size() - e.size(), e.size(), e) == 0;
}

// The words of the interface rules (internal/interface.md, 用词) that the Chinese never uses.
bool ChineseInTheHouseStyle(const std::wstring& text) {
    for (const wchar_t* word : {L"程序", L"软件", L"整台电脑", L"没有", L"没能", L"出声", L"存下", L"请", L"你", L"您", L"它", L"。", L"…", L"！"})
        if (Has(text, word)) return false;
    return true;
}

// Words that keep their capital letter in the middle of a sentence: names, keys, and what Windows writes so.
bool Proper(const std::wstring& word) {
    static const std::set<std::wstring> names{L"Windows", L"Mixbar", L"Solo", L"GPU", L"English", L"Win", L"Shift", L"Ctrl", L"Alt",
                                              L"Jan", L"Feb", L"Mar", L"Apr", L"May", L"Jun", L"Jul", L"Aug", L"Sep", L"Oct",
                                              L"Nov", L"Dec", L"Log", L"Start"};
    return names.contains(word);
}

// The English rules: sentence case, no please, no exclamation marks or ellipses, no full stop at the end, and the words
// of the table. Returns what is wrong, or nothing.
std::wstring EnglishProblem(Str id, const std::wstring& text) {
    const std::wstring name = NameOf(id);
    std::wstring lower;
    for (wchar_t c : text) lower += static_cast<wchar_t>(std::towlower(c));
    for (const wchar_t* word : {L"please", L"program", L"software", L"application", L"failed to", L"whole computer", L"can not", L"cannot"})
        if (Has(lower, word)) return std::wstring(L"says ") + word;
    if (Has(text, L"!") || Has(text, L"...") || Has(text, L"…")) return L"exclaims or trails off";
    if (!text.empty() && text.back() == L'.') return L"ends with a full stop";
    // The first letter: a capital, unless the text begins with a file name, a placeholder or a number, or is for the middle of
    // a sentence. "English" and "中文" are the names of the languages in their own words.
    const bool middle = EndsWith(name, L"InSentence");
    if (!middle && !text.empty() && std::iswlower(text[0]) && !text.starts_with(L"settings.json") && !text.starts_with(L"state.json") &&
        !text.starts_with(L"wheel.sectors"))
        return L"begins in lower case";
    // Every later word with a capital is a name, or begins a sentence or a line.
    size_t i = 0;
    bool first = true;
    while (i < text.size()) {
        while (i < text.size() && !std::iswalpha(text[i])) ++i;
        const size_t begin = i;
        while (i < text.size() && (std::iswalnum(text[i]) || text[i] == L'\'' || text[i] == L'-')) ++i;
        if (begin >= text.size()) break;
        const std::wstring word = text.substr(begin, i - begin);
        size_t before = begin;
        while (before > 0 && text[before - 1] == L' ') --before;
        const bool starts = first || before == 0 || text[before - 1] == L'\n' || text[before - 1] == L'.' || text[before - 1] == L'/';
        if (!starts && std::iswupper(word[0]) && !Proper(word)) return L"has a capital in the middle: " + word;
        first = false;
    }
    return {};
}

}  // namespace

// ---- which language

TEST(LanguageChoiceIsReadFromSettings) {
    CHECK(ParseLanguageChoice(L"auto") == LanguageChoice::Auto);
    CHECK(ParseLanguageChoice(L"en") == LanguageChoice::English && ParseLanguageChoice(L"EN") == LanguageChoice::English);
    CHECK(ParseLanguageChoice(L"zh-CN") == LanguageChoice::Chinese && ParseLanguageChoice(L"zh-cn") == LanguageChoice::Chinese);
    // What this version does not know is Auto, and settings.json keeps it as it is.
    for (const wchar_t* other : {L"", L"fr", L"zh", L"english", L"en-US", L"zh-TW"}) CHECK(ParseLanguageChoice(other) == LanguageChoice::Auto);
    CHECK(std::wstring(LanguageChoiceText(LanguageChoice::Auto)) == L"auto");
    CHECK(std::wstring(LanguageChoiceText(LanguageChoice::English)) == L"en");
    CHECK(std::wstring(LanguageChoiceText(LanguageChoice::Chinese)) == L"zh-CN");

    const auto read = [](const char* text) {
        const std::optional<json::Value> root = json::Parse(text);
        return root ? ReadLanguageChoice(*root) : LanguageChoice::Auto;
    };
    CHECK(read(R"({"language": "zh-CN"})") == LanguageChoice::Chinese);
    CHECK(read(R"({"language": "en", "overlay": {}})") == LanguageChoice::English);
    CHECK(read(R"({"language": 3})") == LanguageChoice::Auto);
    CHECK(read(R"({"language": "klingon"})") == LanguageChoice::Auto);
    CHECK(read("{}") == LanguageChoice::Auto);
}

TEST(LanguageAutoFollowsTheWindowsDisplayLanguage) {
    for (const wchar_t* chinese : {L"zh-CN", L"zh-Hans-CN", L"zh-TW", L"zh-Hant-HK", L"zh", L"ZH-cn", L"zh_CN"})
        CHECK(Resolve(LanguageChoice::Auto, chinese) == Language::Chinese);
    for (const wchar_t* other : {L"en-US", L"en-GB", L"ja-JP", L"de-DE", L"", L"zhx", L"z"})
        CHECK(Resolve(LanguageChoice::Auto, other) == Language::English);
    // A choice is the choice, whatever Windows speaks.
    CHECK(Resolve(LanguageChoice::English, L"zh-CN") == Language::English);
    CHECK(Resolve(LanguageChoice::Chinese, L"en-US") == Language::Chinese);
}

TEST(LanguageOfTheCheckModesIsEnglishUnlessToldOtherwise) {
    CHECK(LanguageArgument({}) == Language::English);
    CHECK(LanguageArgument({L"out.png", L"--lang", L"zh-CN"}) == Language::Chinese);
    CHECK(LanguageArgument({L"--lang", L"en"}) == Language::English);
    CHECK(LanguageArgument({L"--lang", L"fr"}) == Language::English);
    CHECK(LanguageArgument({L"--lang"}) == Language::English);
}

TEST(LanguageSpeakingInLastsWhileItLives) {
    SetLanguage(Language::Chinese);
    {
        SpeakingIn english(Language::English);
        CHECK(CurrentLanguage() == Language::English && Tr(Str::Settings) == L"Settings");
        CHECK(std::wstring(Sample(L"Notepad", L"记事本")) == L"Notepad");
    }
    CHECK(CurrentLanguage() == Language::Chinese && Tr(Str::Settings) == L"设置");
    CHECK(std::wstring(Sample(L"Notepad", L"记事本")) == L"记事本");
}

// ---- the table

TEST(StringsAllHaveBothTexts) {
    std::set<std::wstring> names;
    for (const Str id : AllStrings()) {
        const std::wstring en = TrIn(Language::English, id), zh = TrIn(Language::Chinese, id);
        const bool both = !en.empty() && !zh.empty();
        if (!both) std::printf("    %ls has no text in one of the languages\n", NameOf(id));
        CHECK(both);
        names.insert(NameOf(id));
    }
    CHECK(names.size() == static_cast<size_t>(Str::Count));
    CHECK(TrIn(Language::English, Str::NothingPlaying) == L"Nothing playing" && TrIn(Language::Chinese, Str::NothingPlaying) == L"无媒体播放");
}

// Both texts take the same numbers and names. The Chinese of a problem in setup says where it was in a column of its own,
// which the English leaves out: the step it failed in says that already.
TEST(StringsTakeTheSamePiecesInBothLanguages) {
    for (const Str id : AllStrings()) {
        std::set<std::wstring> en = Placeholders(TrIn(Language::English, id)), zh = Placeholders(TrIn(Language::Chinese, id));
        if (id == Str::ProblemAt || id == Str::ProblemAtBecause) zh.erase(L"{0}");
        if (en != zh) std::printf("    %ls has other placeholders in English than in Chinese\n", NameOf(id));
        CHECK(en == zh);
    }
}

TEST(StringsInChineseFollowTheHouseStyle) {
    for (const Str id : AllStrings()) {
        const bool ok = ChineseInTheHouseStyle(TrIn(Language::Chinese, id));
        if (!ok) std::printf("    %ls breaks the Chinese wording rules\n", NameOf(id));
        CHECK(ok);
    }
}

TEST(StringsInEnglishFollowTheHouseStyle) {
    for (const Str id : AllStrings()) {
        const std::wstring problem = EnglishProblem(id, TrIn(Language::English, id));
        if (!problem.empty()) std::printf("    %ls %ls\n", NameOf(id), problem.c_str());
        CHECK(problem.empty());
    }
    // The checks themselves.
    CHECK(!EnglishProblem(Str::Settings, L"Please wait").empty());
    CHECK(!EnglishProblem(Str::Settings, L"Saved.").empty());
    CHECK(!EnglishProblem(Str::Settings, L"saved").empty());
    CHECK(!EnglishProblem(Str::Settings, L"Replay Saved").empty());
    CHECK(!EnglishProblem(Str::Settings, L"Failed to save").empty());
    CHECK(!EnglishProblem(Str::Settings, L"Closed the program").empty());
    CHECK(EnglishProblem(Str::Settings, L"Start Mixbar with Windows").empty());
}

// The words of the interface rules where they give one.
TEST(StringsUseTheWordsOfTheInterfaceRules) {
    const auto en = [](Str id) { return TrIn(Language::English, id); };
    CHECK(en(Str::Wheel) == L"Wheel" && en(Str::Overlay) == L"Overlay" && en(Str::Widgets) == L"Widgets");
    CHECK(en(Str::ReplayBuffer) == L"Replay buffer" && en(Str::Solo) == L"Solo" && en(Str::AppVolume) == L"App volume");
    CHECK(en(Str::OutputDevices) == L"Output devices" && en(Str::OutputDevice) == L"Output device" && en(Str::Media) == L"Media");
    CHECK(en(Str::WheelOutput) == L"Output");  // the wheel's sector only, for room
    CHECK(en(Str::SoundHistory) == L"Sound history" && en(Str::LiveSources) == L"Live sources" && en(Str::Settings) == L"Settings");
    CHECK(en(Str::SystemAudio) == L"System audio" && en(Str::MasterVolume) == L"Master volume" && en(Str::SystemSounds) == L"System sounds");
    CHECK(en(Str::SaveReplay) == L"Save replay" && en(Str::ReplaySaved) == L"Replay saved" && en(Str::CouldNotSave) == L"Couldn't save");
    CHECK(en(Str::MuteApp) == L"Mute app" && en(Str::NoAppInFront) == L"No app in front" && en(Str::NoOutputDevices) == L"No output devices");
    CHECK(en(Str::NothingPlaying) == L"Nothing playing" && en(Str::HideWidgets) == L"Hide widgets");
}

// ---- numbers and names

TEST(StringsPutNumbersAndNamesWhereEachLanguageWantsThem) {
    CHECK(TrIn(Language::English, Str::SettingsBrokenAt, 3) == L"settings.json has an error on line 3");
    CHECK(TrIn(Language::Chinese, Str::SettingsBrokenAt, 3) == L"settings.json 第 3 行有错误");
    CHECK(TrIn(Language::English, Str::WaitingFor, L"Notepad") == L"Waiting for Notepad to play");
    CHECK(TrIn(Language::Chinese, Str::WaitingFor, L"记事本") == L"等待记事本播放");
    // A name of Latin letters among Chinese characters gets a space on each side where it meets them, and only there.
    CHECK(TrIn(Language::Chinese, Str::WaitingFor, L"Notepad") == L"等待 Notepad 播放");
    CHECK(TrIn(Language::Chinese, Str::AppClosed, L"Spotify") == L"Spotify 已退出");
    CHECK(TrIn(Language::Chinese, Str::AppClosed, L"网易云音乐") == L"网易云音乐已退出");
    CHECK(TrIn(Language::Chinese, Str::HotkeyInvalid, L"叠层", L"shift+m") == L"叠层热键「shift+m」无效");
    CHECK(TrIn(Language::English, Str::HotkeyInvalid, L"Overlay", L"shift+m") == L"Overlay hotkey “shift+m” isn't valid");
    // Two pieces, in another order where the language needs it.
    CHECK(TrIn(Language::English, Str::EndedLastedAtLeast, L"14:03", L"3 s") == L"Ended 14:03, lasted at least 3 s");
    CHECK(TrIn(Language::Chinese, Str::EndedLastedAtLeast, L"14:03", L"3 秒") == L"14:03 结束，至少持续 3 秒");
    CHECK(TrIn(Language::English, Str::HotkeySameAsHotkey, L"Mute app", L"overlay") == L"Mute app hotkey is the same as the overlay's");
    // The language of the moment.
    {
        SpeakingIn english(Language::English);
        CHECK(Tr(Str::SaveLast, Tr(Str::Seconds, 30)) == L"Save last 30 s");
        CHECK(Tr(Str::ErrorNumber, 32) == L"Error 32");
    }
    CHECK(Tr(Str::SaveLast, Tr(Str::Seconds, 30)) == L"保存最近 30 秒");
    CHECK(Tr(Str::ErrorNumber, 32) == L"错误 32");
}

TEST(StringsFillLeavesWhatIsNotAPlaceholder) {
    CHECK(Fill(L"{0} and {1}", {L"a"}, Language::English) == L"a and {1}");
    CHECK(Fill(L"{x} {} {0", {L"a"}, Language::English) == L"{x} {} {0");
    CHECK(Fill(L"{0}{0}", {L"ab"}, Language::English) == L"abab");
    CHECK(Fill(L"共{0}个", {L""}, Language::Chinese) == L"共个");
    CHECK(Fill(L"共{0}个", {L"12"}, Language::Chinese) == L"共 12 个");
    CHECK(Fill(L"「{0}」", {L"ab"}, Language::Chinese) == L"「ab」");  // a bracket is not a character beside which a space goes
}
