#include "app/words.h"

#include <windows.h>

#include <utility>

#include "core/log.h"

namespace mixbar::words {

namespace {

constexpr wchar_t kGear = 0xE713, kUnknown = 0xE9CE;

ui::Notice Say(std::wstring title, std::wstring text, wchar_t glyph = kGear) {
    return {std::move(title), std::move(text), {}, glyph, ui::Notice::Tone::Quiet};
}

}  // namespace

ui::Notice Files(Store::Trouble settings, int line, Store::Trouble state) {
    using Trouble = Store::Trouble;
    if (settings == Trouble::Broken) return Say(Fmt(L"settings.json 第 %d 行有错误", line), L"其后的设置未生效");
    if (settings == Trouble::Locked) return Say(L"无法打开 settings.json", L"使用默认设置，更改不会保存");
    if (state == Trouble::Broken) return Say(L"state.json 已损坏", L"布局可能不完整");
    if (state == Trouble::Locked) return Say(L"无法打开 state.json", L"布局未恢复，更改不会保存");
    return {};
}

ui::Notice NotSaved(Kept what, unsigned long error) {
    std::wstring why;
    switch (error) {
    case ERROR_DISK_FULL:
    case ERROR_HANDLE_DISK_FULL: why = L"磁盘空间不足"; break;
    case ERROR_ACCESS_DENIED:
    case ERROR_WRITE_PROTECT: why = L"无写入权限"; break;
    default: why = Fmt(L"错误 %u", error);
    }
    return Say(what == Kept::Settings ? L"设置保存失败" : L"布局保存失败", std::move(why));
}

ui::Notice HotkeyInvalid(const std::wstring& text, const std::wstring& used) {
    return Say(L"叠层热键「" + text + L"」无效", L"使用 " + used);
}

ui::Notice HotkeyTaken() {
    return Say(L"叠层热键与轮盘相同", L"叠层热键未启用");
}

ui::Notice NoSuchSector(const std::wstring& id) {
    return Say(L"未知扇区「" + id + L"」", L"settings.json 的 wheel.sectors", kUnknown);  // the glyph it has on the wheel
}

ui::Notice AtLogonNotChanged() {
    return Say(L"登录时启动", L"更改失败");
}

std::vector<ui::Notice> All() {
    using Trouble = Store::Trouble;
    return {Files(Trouble::Broken, 3, Trouble::None),
            Files(Trouble::Locked, 0, Trouble::None),
            Files(Trouble::None, 0, Trouble::Broken),
            Files(Trouble::None, 0, Trouble::Locked),
            NotSaved(Kept::Settings, ERROR_DISK_FULL),
            NotSaved(Kept::Layout, ERROR_ACCESS_DENIED),
            NotSaved(Kept::Layout, ERROR_SHARING_VIOLATION),
            HotkeyInvalid(L"shift+m", L"Win+Shift+X"),
            HotkeyTaken(),
            NoSuchSector(L"output.next"),
            AtLogonNotChanged()};
}

std::wstring TrayTip(const std::wstring& wheel, const std::wstring& overlay) {
    return L"Mixbar\n轮盘  " + wheel + (overlay.empty() ? L"" : L"\n叠层  " + overlay);
}

std::wstring CannotStart(const std::wstring& log) {
    return L"Mixbar 无法启动：创建轮盘窗口或图形设备失败\n\n日志：" + log;
}

}  // namespace mixbar::words
