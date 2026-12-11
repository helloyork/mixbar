// What Mixbar itself says, word by word, and what the sectors of the wheel are called before their features are asked.
#include <windows.h>

#include <dwrite.h>
#include <wrl/client.h>

#include <string>
#include <vector>

#include "app/actions.h"
#include "app/words.h"
#include "check.h"
#include "core/language.h"
#include "core/tr.h"
#include "features/solo.h"

using namespace mixbar;
using Trouble = Store::Trouble;

namespace {

bool Is(const ui::Notice& n, const wchar_t* title, const wchar_t* text) {
    return n.title == title && n.text == text && n.glyph && n.iconPath.empty() && n.tone == ui::Notice::Tone::Quiet;
}

// The wording rules of CONTRIBUTING.md for everything the interface says, as far as they can be checked.
bool InTheHouseStyle(const std::wstring& text) {
    for (const wchar_t* word : {L"程序", L"软件", L"整台电脑", L"没有", L"没能", L"出声", L"存下", L"请", L"你", L"您", L"它", L"。", L"…", L"！"})
        if (text.find(word) != std::wstring::npos) return false;
    return true;
}

}  // namespace

TEST(AppSaysWhatIsWrongWithItsFiles) {
    CHECK(words::Files(Trouble::None, 0, Trouble::None).title.empty());
    CHECK(Is(words::Files(Trouble::Broken, 3, Trouble::None), L"settings.json 第 3 行有错误", L"其后的设置未生效"));
    CHECK(Is(words::Files(Trouble::Locked, 0, Trouble::None), L"无法打开 settings.json", L"使用默认设置，更改不会保存"));
    CHECK(Is(words::Files(Trouble::None, 0, Trouble::Broken), L"state.json 已损坏", L"布局可能不完整"));
    CHECK(Is(words::Files(Trouble::None, 0, Trouble::Locked), L"无法打开 state.json", L"布局未恢复，更改不会保存"));
    // One card, about the file that the user writes themselves.
    CHECK(words::Files(Trouble::Broken, 7, Trouble::Broken).title == L"settings.json 第 7 行有错误");
    CHECK(words::Files(Trouble::Locked, 0, Trouble::Broken).title == L"无法打开 settings.json");
}

TEST(AppSaysWhatWasNotSavedAndWhy) {
    using enum words::Kept;
    CHECK(Is(words::NotSaved(Settings, ERROR_DISK_FULL), L"设置保存失败", L"磁盘空间不足"));
    CHECK(Is(words::NotSaved(Layout, ERROR_HANDLE_DISK_FULL), L"布局保存失败", L"磁盘空间不足"));
    CHECK(Is(words::NotSaved(Layout, ERROR_ACCESS_DENIED), L"布局保存失败", L"无写入权限"));
    CHECK(Is(words::NotSaved(Settings, ERROR_WRITE_PROTECT), L"设置保存失败", L"无写入权限"));
    CHECK(Is(words::NotSaved(Layout, ERROR_SHARING_VIOLATION), L"布局保存失败", L"错误 32"));
}

TEST(AppSaysWhatIsWrongInTheSettings) {
    CHECK(Is(words::HotkeyInvalid(Hotkey::Overlay, L"shift+m", L"Win+Shift+X"), L"叠层热键「shift+m」无效", L"使用 Win+Shift+X"));
    CHECK(Is(words::HotkeyTaken(Hotkey::Overlay, Hotkey::Wheel), L"叠层热键与轮盘相同", L"叠层热键未启用"));
    CHECK(Is(words::HotkeyInvalid(Hotkey::Mute, L"m", L"Win+Shift+M"), L"静音应用热键「m」无效", L"使用 Win+Shift+M"));
    CHECK(Is(words::HotkeyInvalid(Hotkey::Mute, L"m", L""), L"静音应用热键「m」无效", L"静音应用热键未启用"));
    CHECK(Is(words::HotkeyTaken(Hotkey::Mute, Hotkey::Wheel), L"静音应用热键与轮盘相同", L"静音应用热键未启用"));
    CHECK(Is(words::HotkeyTaken(Hotkey::Mute, Hotkey::Overlay), L"静音应用热键与叠层热键相同", L"静音应用热键未启用"));
    CHECK(Is(words::NoSuchSector(L"output.next"), L"未知扇区「output.next」", L"settings.json 的 wheel.sectors"));
}

TEST(AppTrayTipNamesTheHotkeys) {
    CHECK(words::TrayTip(L"Win+Shift+Z", L"Win+Shift+X", L"Win+Shift+M") ==
          L"Mixbar\n轮盘  Win+Shift+Z\n叠层  Win+Shift+X\n静音应用  Win+Shift+M");
    CHECK(words::TrayTip(L"Win+Shift+Z", L"", L"Win+Shift+M") == L"Mixbar\n轮盘  Win+Shift+Z\n静音应用  Win+Shift+M");
    CHECK(words::TrayTip(L"Win+Shift+Z", L"Win+Shift+X", L"") == L"Mixbar\n轮盘  Win+Shift+Z\n叠层  Win+Shift+X");
    CHECK(words::TrayTip(L"Win+Shift+Z", L"", L"") == L"Mixbar\n轮盘  Win+Shift+Z");
    // The tray cuts a tip at 127 characters; the longest hotkeys there can be fit with room to spare.
    CHECK(words::TrayTip(L"Win+Shift+Z", L"Win+Ctrl+Alt+Shift+F24", L"Win+Ctrl+Alt+Shift+F23").size() < 128);
}

TEST(AppSpeaksInTheHouseStyle) {
    const std::vector<ui::Notice> all = words::All();
    CHECK(all.size() >= 10);
    for (const ui::Notice& n : all) CHECK(!n.title.empty() && !n.text.empty() && InTheHouseStyle(n.title) && InTheHouseStyle(n.text));
    CHECK(InTheHouseStyle(words::NoHotkeys()) && InTheHouseStyle(words::TrayTip(L"A", L"B", L"C")));
    CHECK(Is(words::AtLogonNotChanged(), L"登录时启动", L"更改失败"));
    // A box that stays until it is answered may say it in a sentence, and says where to look.
    CHECK(words::CannotStart(L"D:\\x\\mixbar.log").find(L"D:\\x\\mixbar.log") != std::wstring::npos);
}

TEST(AppWheelHasEightSectorsWithShortNames) {
    const Store settings;
    const std::vector<std::wstring> ids = SectorIds(settings);
    const Actions none;
    const std::vector<wheel::Item> items = DescribeSectors(ids, none, nullptr);
    const std::vector<std::wstring> names{L"输出设备", L"播放/暂停", L"Solo", L"静音应用", L"隐藏挂件", L"保存回放", L"叠层", L"发声记录"};
    CHECK(items.size() == names.size());
    for (size_t i = 0; i < items.size(); ++i)
        CHECK(items[i].label == names[i] && (items[i].glyph || !items[i].iconText.empty()) && InTheHouseStyle(names[i]));
    // Solo is written S, as on mixing desks, before the feature is asked as well.
    CHECK(items[2].iconText == kSoloIcon && !items[2].glyph);
    // One that there is not keeps its place, under the name that the user gave it.
    const std::vector<wheel::Item> other = DescribeSectors({L"media.next", L"nonsense", L"who"}, none, nullptr);
    CHECK(other.size() == 3 && other[0].label == L"下一首" && other[1].label == L"nonsense" && other[1].glyph && other[2].label == L"发声记录");
}

// ---- in English

TEST(AppSaysItInEnglish) {
    SpeakingIn english(Language::English);
    using Trouble = Store::Trouble;
    CHECK(Is(words::Files(Trouble::Broken, 3, Trouble::None), L"settings.json has an error on line 3", L"Settings after it aren't applied"));
    CHECK(Is(words::Files(Trouble::Locked, 0, Trouble::None), L"Couldn't open settings.json", L"Using default settings; changes won't be saved"));
    CHECK(Is(words::Files(Trouble::None, 0, Trouble::Broken), L"state.json is damaged", L"Layout may be incomplete"));
    CHECK(Is(words::NotSaved(words::Kept::Settings, ERROR_DISK_FULL), L"Couldn't save settings", L"Not enough disk space"));
    CHECK(Is(words::NotSaved(words::Kept::Layout, ERROR_SHARING_VIOLATION), L"Couldn't save layout", L"Error 32"));
    CHECK(Is(words::HotkeyInvalid(Hotkey::Overlay, L"shift+m", L"Win+Shift+X"), L"Overlay hotkey \u201Cshift+m\u201D isn't valid", L"Using Win+Shift+X"));
    CHECK(Is(words::HotkeyInvalid(Hotkey::Mute, L"m", L""), L"Mute app hotkey \u201Cm\u201D isn't valid", L"Mute app hotkey is off"));
    CHECK(Is(words::HotkeyTaken(Hotkey::Mute, Hotkey::Wheel), L"Mute app hotkey is the same as the wheel's", L"Mute app hotkey is off"));
    CHECK(Is(words::HotkeyTaken(Hotkey::Mute, Hotkey::Overlay), L"Mute app hotkey is the same as the overlay hotkey", L"Mute app hotkey is off"));
    CHECK(Is(words::NoSuchSector(L"output.next"), L"Unknown sector \u201Coutput.next\u201D", L"wheel.sectors in settings.json"));
    CHECK(Is(words::AtLogonNotChanged(), L"Start at sign-in", L"Couldn't change"));
    CHECK(words::TrayTip(L"Win+Shift+Z", L"Win+Shift+X", L"Win+Shift+M") == L"Mixbar\nWheel  Win+Shift+Z\nOverlay  Win+Shift+X\nMute app  Win+Shift+M");
    // The tray cuts a tip at 127 characters, in English too.
    CHECK(words::TrayTip(L"Win+Shift+Z", L"Win+Ctrl+Alt+Shift+F24", L"Win+Ctrl+Alt+Shift+F23").size() < 128);
    for (const ui::Notice& n : words::All()) CHECK(!n.title.empty() && !n.text.empty() && n.text.back() != L'.');
    CHECK(words::CannotStart(L"D:\\x\\mixbar.log").find(L"D:\\x\\mixbar.log") != std::wstring::npos);

    const std::vector<wheel::Item> items = DescribeSectors(SectorIds(Store()), Actions(), nullptr);
    const std::vector<std::wstring> names{L"Output device", L"Play/pause", L"Solo", L"Mute app", L"Hide widgets", L"Save replay", L"Overlay", L"Sound history"};
    CHECK(items.size() == names.size());
    for (size_t i = 0; i < items.size() && i < names.size(); ++i) CHECK(items[i].label == names[i]);
}

namespace {

// How wide a line is in the wheel's fonts (libs/wheel/src/paint.cpp), in DIPs.
float WheelWidth(const std::wstring& text, float size, bool semibold = false) {
    static IDWriteFactory* dwrite = [] {
        IDWriteFactory* f = nullptr;
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&f));
        return f;
    }();
    Microsoft::WRL::ComPtr<IDWriteTextFormat> format;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    DWRITE_TEXT_METRICS m{};
    if (!dwrite ||
        FAILED(dwrite->CreateTextFormat(L"Segoe UI", nullptr, semibold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                                        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"zh-CN", &format)) ||
        FAILED(dwrite->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format.Get(), 10000, 100, &layout)) ||
        FAILED(layout->GetMetrics(&m)))
        return 10000;
    return m.widthIncludingTrailingWhitespace;
}

}  // namespace

// Every word the wheel can show fits where it is drawn, in both languages: a label 84 DIPs wide, the line under it 68,
// and in the centre a value and a caption 88 wide. None of them ends in an ellipsis that the Chinese did not have.
TEST(AppWheelWordsFitTheWheelInBothLanguages) {
    const Str labels[] = {Str::OutputDevice, Str::PlayPause, Str::Play, Str::Pause, Str::Previous, Str::Next, Str::Solo, Str::MuteApp, Str::Unmute,
                          Str::HideWidgets, Str::ShowWidgets, Str::AddWidget, Str::SaveReplay, Str::ReplayBuffer, Str::Overlay, Str::SoundHistory};
    const Str details[] = {Str::Off, Str::Waiting, Str::Empty, Str::NothingYet, Str::LessThanASecond, Str::SystemShort};
    const Str captions[] = {Str::NoDevices, Str::NoOtherDevices, Str::DeviceDisconnected};
    const auto fits = [](const std::wstring& text, float size, float room, bool semibold = false) {
        const float width = WheelWidth(text, size, semibold);
        if (width > room) std::printf("    %ls is %.1f wide, %.0f too much for the wheel\n", text.c_str(), width, room);
        return width <= room;
    };
    for (const Language language : {Language::English, Language::Chinese}) {
        SpeakingIn speaking(language);
        for (const Str s : labels) CHECK(fits(Tr(s), 12.5f, 84));
        for (const Str s : details) CHECK(fits(Tr(s), 10.5f, 68));
        CHECK(fits(Tr(Str::MinutesAndSeconds, 4, 59), 10.5f, 68));
        for (const Str s : captions) CHECK(fits(Tr(s), 11.5f, 88));
        CHECK(fits(Tr(Str::MutedValue), 26, 88, true) && fits(L"100%", 26, 88, true));
    }
}
