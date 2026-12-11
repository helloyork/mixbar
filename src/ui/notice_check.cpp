#include "ui/notice_check.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "core/log.h"
#include "core/measure.h"
#include "core/tr.h"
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
        const std::wstring names[] = {Sample(L"Windows Explorer", L"资源管理器"), L"Microsoft Management Console",
                                      Sample(L"A game with a very long name: Ultimate Deluxe Edition of the Year", L"名字很长的一个游戏：终极豪华年度完整版 (Ultimate Edition)"),
                                      Tr(Str::NoAppInFront)};
        const int i = c.shown % 4;
        const Notice n{names[i], Tr(c.shown % 2 ? Str::Muted : Str::Unmuted), *programs[i] ? windows + std::wstring(programs[i]) : L"",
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
    const std::wstring kLong = Sample(L"A game with a very long name: Ultimate Deluxe Edition of the Year", L"名字很长的一个游戏：终极豪华年度完整版 (Ultimate Edition)");
    using Tone = Notice::Tone;
    return {
        {L"Microsoft Edge", Tr(Str::Muted), edge, 0xE74F, Tone::Off},
        {L"Microsoft Edge", Tr(Str::Unmuted), edge, 0xE767, Tone::Plain},
        {L"Microsoft Edge", Tr(Str::Solo), edge, 0, Tone::Plain, nullptr, L"S"},
        {Tr(Str::SystemSounds), Tr(Str::Solo), L"", 0, Tone::Plain, nullptr, L"S"},  // no program, so no picture: Solo's letter
        {L"Microsoft Edge", Tr(Str::SoloOff), edge, 0xE767, Tone::Plain},
        {L"Microsoft Edge", Tr(Str::ClosedSoloOff), edge, 0xE767, Tone::Plain},
        {L"Windows Media Player", Tr(Str::CouldNotMute), player, 0xE992, Tone::Quiet},
        {Sample(L"Sample app", L"示例应用"), Tr(Str::Muted), windows + std::wstring(L"\\no-such-program.exe"), 0xE74F, Tone::Off},
        {Tr(Str::NoAppInFront), L"", L"", 0xE992, Tone::Quiet},
        {L"Gaming Headset", L"", L"", 0xE7F6, Tone::Plain},
        {L"Gaming Headset", Tr(Str::CouldNotSwitch), L"", 0xE7F6, Tone::Quiet},
        {L"Gaming Headset", Tr(Str::NotSwitchedForCommunications), L"", 0xE7F6, Tone::Plain},
        {Tr(Str::NoOutputDevices), L"", L"", 0xE7F5, Tone::Quiet},
        {L"Spotify", Tr(Str::NotResponding), L"", 0xE768, Tone::Quiet},
        {L"Spotify", Tr(Str::CannotPlayOrPause), L"", 0xE768, Tone::Quiet},
        {Tr(Str::ReplaySaved), Tr(Str::Seconds, 30), L"", 0xE74E, Tone::Plain},
        {Tr(Str::ReplaySaved), Tr(Str::LengthSilent, Tr(Str::MinutesAndSeconds, 1, 20)), L"", 0xE74E, Tone::Plain},
        {Tr(Str::CouldNotSave), Tr(Str::DiskFull), L"", 0xE74E, Tone::Quiet},
        {Tr(Str::CouldNotSave), Tr(Str::CannotWriteToFolder), L"", 0xE74E, Tone::Quiet},
        {Tr(Str::ReplayBufferOff), L"", L"", 0xE7C8, Tone::Quiet},
        {kLong, Tr(Str::Muted), game, 0xE74F, Tone::Off},
        {kLong, Tr(Str::Unmuted), game, 0xE767, Tone::Plain},
        {kLong, Tr(Str::CouldNotTurnOnSolo), game, 0xE992, Tone::Quiet},
        {Sample(L"Steam Streaming Speakers (Steam Streaming Speakers) with a long ending", L"Steam Streaming Speakers (Steam Streaming Speakers) 以及一个很长的后缀"),
         L"", L"", 0xE7F5, Tone::Plain},
        {kLong, Sample(L"A sentence too long to fit with the name, so that both are cut short", L"一句太长的话，长到和名字一起放不下，所以两样都要截短"), game, 0xE767,
         Tone::Plain},
        {Sample(L"Short name", L"短名字"),
         Sample(L"A sentence too long for one card, so that it alone is cut short, and the name stays whole, every letter of it",
                L"一句太长的话，长到一张卡片里放不下，所以只有它自己要截短，而名字还是完整的，一个字也不少"),
         game, 0xE767, Tone::Plain},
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
