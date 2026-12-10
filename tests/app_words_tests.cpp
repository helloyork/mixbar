// What Mixbar itself says, word by word, and what the sectors of the wheel are called before their features are asked.
#include <windows.h>

#include <string>
#include <vector>

#include "app/actions.h"
#include "app/words.h"
#include "check.h"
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
    CHECK(InTheHouseStyle(words::kNoHotkeys) && InTheHouseStyle(words::TrayTip(L"A", L"B", L"C")));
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
