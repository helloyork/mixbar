#include "ui/notice_check.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "core/log.h"
#include "core/measure.h"
#include "ui/device.h"
#include "ui/offscreen.h"

namespace mixbar::ui {

namespace {

using namespace measure;

struct Check {
    NoticeCard* card = nullptr;
    int count = 0, shown = 0;
    double first = 0, lost = 0;  // how long Show took, in milliseconds
    std::vector<double> again, replaced;
    struct Slow {
        int number;
        double ms, ran;
    };
    std::vector<Slow> slow;  // the later ones that took more than 5 ms
    bool loggedFirst = false;
    double idleCpu = 0;
    enum class Step { Show, Gone, Idle } step = Step::Show;
};
Check g_check;

void CALLBACK Next(HWND, UINT, UINT_PTR id, DWORD);

void In(UINT ms) {
    SetTimer(nullptr, 0, ms, Next);
}

void CALLBACK Next(HWND, UINT, UINT_PTR id, DWORD) {
    KillTimer(nullptr, id);
    Check& c = g_check;
    const bool visible = c.card->Visible();
    if (c.step == Check::Step::Show && c.shown < c.count) {
        // Every tenth waits until the last has gone.
        if (c.shown % 10 == 1 && visible) return In(50);
        if (c.shown == 1 && !std::exchange(c.loggedFirst, true)) {
            LogHeld(L"after the first notice has gone");
            return In(500);  // not right after a line in the log: the next would wait for the last
        }
        if (c.shown == c.count / 2) Device::Get(Renderer::Software)->Lose();
        wchar_t windows[MAX_PATH] = L"";
        GetWindowsDirectoryW(windows, MAX_PATH);
        const wchar_t* const programs[] = {L"\\explorer.exe", L"\\System32\\mmc.exe", L"\\regedit.exe", L""};
        const wchar_t* const names[] = {L"资源管理器", L"Microsoft Management Console", L"名字很长的一个游戏：终极豪华年度完整版 (Ultimate Edition)", L"无前台应用"};
        const int i = c.shown % 4;
        const Notice n{names[i], c.shown % 2 ? L"已静音" : L"已取消静音", *programs[i] ? windows + std::wstring(programs[i]) : L"",
                       static_cast<wchar_t>(c.shown % 2 ? 0xE74F : 0xE767), static_cast<Notice::Tone>(c.shown % 3)};
        const double ranBefore = ThreadMilliseconds();
        const double before = Milliseconds();
        c.card->Show(n);
        const double took = Milliseconds() - before;
        const double ran = ThreadMilliseconds() - ranBefore;
        if (c.shown == 0) c.first = took;
        else if (c.shown == c.count / 2) c.lost = took;
        else (visible ? c.replaced : c.again).push_back(took);
        if (c.shown > 0 && took > 5) c.slow.push_back({c.shown + 1, took, ran});
        ++c.shown;
        return In(30);
    }
    if (c.step == Check::Step::Show) {
        Log(L"check: the first Show: %.2f ms; with the device lost: %.2f ms", c.first, c.lost);
        LogTimes(L"Show in place of another", c.replaced);
        LogTimes(L"Show after the last has gone", c.again);
        for (const Check::Slow& s : c.slow)
            Log(L"check: number %d took %.2f ms; the thread ran for %.2f ms of it", s.number, s.ms, s.ran);
        c.step = Check::Step::Gone;
    }
    if (c.step == Check::Step::Gone) {
        if (visible) return In(100);
        LogHeld(L"after the last notice has gone");
        c.step = Check::Step::Idle;
        c.idleCpu = -1;
        return In(1000);
    }
    if (c.idleCpu < 0) {
        c.idleCpu = CpuMilliseconds();
        return In(10000);
    }
    Log(L"check: CPU time in 10 s without a notice: %.1f ms", CpuMilliseconds() - c.idleCpu);
    LogHeld(L"at the end");
    Log(L"check: done");
}

std::vector<Notice> Examples() {
    wchar_t windows[MAX_PATH] = L"C:\\Windows", programs[MAX_PATH] = L"C:\\Program Files (x86)";
    GetWindowsDirectoryW(windows, MAX_PATH);
    ExpandEnvironmentStringsW(L"%ProgramFiles(x86)%", programs, MAX_PATH);
    const std::wstring edge = programs + std::wstring(L"\\Microsoft\\Edge\\Application\\msedge.exe"), player = programs + std::wstring(L"\\Windows Media Player\\wmplayer.exe");
    const std::wstring game = windows + std::wstring(L"\\System32\\mmc.exe");
    constexpr const wchar_t* kLong = L"名字很长的一个游戏：终极豪华年度完整版 (Ultimate Edition)";
    using Tone = Notice::Tone;
    return {
        {L"Microsoft Edge", L"已静音", edge, 0xE74F, Tone::Off},
        {L"Microsoft Edge", L"已取消静音", edge, 0xE767, Tone::Plain},
        {L"Microsoft Edge", L"Solo", edge, 0, Tone::Plain, nullptr, L"S"},
        {L"系统声音", L"Solo", L"", 0, Tone::Plain, nullptr, L"S"},  // no program, so no picture: Solo's letter
        {L"Microsoft Edge", L"Solo 已关闭", edge, 0xE767, Tone::Plain},
        {L"Windows Media Player", L"静音失败", player, 0xE992, Tone::Quiet},
        {L"示例应用", L"已静音", windows + std::wstring(L"\\no-such-program.exe"), 0xE74F, Tone::Off},
        {L"无前台应用", L"", L"", 0xE992, Tone::Quiet},
        {L"Gaming Headset", L"", L"", 0xE7F6, Tone::Plain},
        {L"Gaming Headset", L"切换失败", L"", 0xE7F6, Tone::Quiet},
        {L"无输出设备", L"", L"", 0xE7F5, Tone::Quiet},
        {L"Spotify", L"无响应", L"", 0xE768, Tone::Quiet},
        {L"已保存回放", L"30 秒", L"", 0xE74E, Tone::Plain},
        {L"保存失败", L"磁盘空间不足", L"", 0xE74E, Tone::Quiet},
        {L"回放缓冲未开启", L"", L"", 0xE7C8, Tone::Quiet},
        {kLong, L"已静音", game, 0xE74F, Tone::Off},
        {kLong, L"已取消静音", game, 0xE767, Tone::Plain},
        {L"Steam Streaming Speakers (Steam Streaming Speakers) 以及一个很长的后缀", L"", L"", 0xE7F5, Tone::Plain},
        {kLong, L"一句太长的话，长到和名字一起放不下，所以两样都要截短", game, 0xE767, Tone::Plain},
        {L"短名字", L"一句太长的话，长到一张卡片里放不下，所以只有它自己要截短，而名字还是完整的，一个字也不少", game, 0xE767, Tone::Plain},
    };
}

}  // namespace

bool RenderNotices(const std::wstring& folder, int dpi, const std::vector<Notice>& more) {
    std::vector<Notice> all = Examples();
    all.insert(all.end(), more.begin(), more.end());
    constexpr float kLine = 64, kColumn = 520;
    constexpr size_t kLines = 11;
    const float scale = dpi / 96.0f, columns = std::ceil(static_cast<float>(all.size()) / kLines);
    const Size sheet{columns * kColumn, kLines * kLine + 32};
    Offscreen out(sheet, scale);
    if (!out.Ok()) return false;
    out.Backdrop();
    Scene scene;
    scene.Resize(sheet, scale);
    for (size_t i = 0; i < all.size(); ++i) {
        if (!all[i].iconPath.empty()) program_icons::Load(all[i].iconPath, static_cast<int>(std::lround(NoticeView::kPicture * scale)));
        Layer& layer = scene.AddLayer();
        layer.SetOutset(theme::kNoticeShadow.Extent());
        layer.SetRoot<NoticeView>().Set(all[i]);
        const Size size = layer.Measure({kColumn - 40, kLine});
        layer.SetBounds({24 + static_cast<float>(i / kLines) * kColumn, 24 + static_cast<float>(i % kLines) * kLine, size.w, size.h});
    }
    scene.Layout();
    out.Draw(scene, {0, 0});
    return out.Save(folder + Fmt(L"\\notices-%d.png", dpi));
}

void StartNoticeCheck(NoticeCard& card, int count) {
    g_check = {};
    g_check.card = &card;
    g_check.count = count;
    LogHeld(L"before the first notice");
    In(1000);
}

}  // namespace mixbar::ui
