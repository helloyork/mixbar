#include "overlay/check.h"

#include <windows.h>

#include <shlobj.h>

#include <algorithm>
#include <cmath>
#include <iterator>

#include "core/log.h"
#include "core/measure.h"
#include "overlay/samples.h"
#include "ui/offscreen.h"

namespace mixbar::overlay {

namespace {

// ---- pictures

struct NoNotices : ui::Notices {
    void Show(const ui::Notice&) override {}
};
struct NoShell : Shell {
    void ToggleOverlay() override {}
    void ShowPanel(const std::wstring&) override {}
    void ToggleWidgets() override {}
    bool WidgetsShown() const override { return true; }
};

// The overlay on a screen that is not there, with a hand and a clock.
struct Model {
    Store settings, state;
    NoNotices notices;
    NoShell shell;
    Services services{settings, state, notices, shell};
    Panels panels;
    ui::Scene scene;
    double time = 1;
    std::unique_ptr<Desk> desk;

    explicit Model(const Screen& screen) {
        RegisterSamplePanels(services, panels);
        scene.clock = [this] { return time; };
        scene.Resize(screen.InDips(), screen.Scale());
        desk = std::make_unique<Desk>(scene, state, panels);
        desk->Show(screen);
    }
    void Wait(double seconds) {
        for (const double end = time + seconds; time < end;) {
            time += 0.01;
            scene.RunTimers();
            if (scene.WantsFrame()) scene.Frame();
            scene.Layout();
        }
    }
    void Press(Point at) {
        time += 1;
        scene.PointerMove(at);
        scene.PointerDown(at);
    }
    void Move(Point from, Point to) {
        for (int i = 1; i <= 50; ++i) {
            Wait(0.01);
            scene.PointerMove({from.x + (to.x - from.x) * i / 50, from.y + (to.y - from.y) * i / 50});
        }
        Wait(0.2);
    }
    // By its title bar, to where its top left corner is to be.
    void Carry(const wchar_t* panel, Point to, bool drop) {
        const Rect from = desk->BoundsOf(*panels.Find(panel));
        const Point hand{90, 24};
        Press(from.Origin() + hand);
        Move(from.Origin() + hand, to + hand);
        if (drop) scene.PointerUp(to + hand);
        Wait(drop ? 0.4 : 0);
    }
};

bool Save(Model& model, const Screen& screen, const std::wstring& path) {
    ui::Offscreen out(screen.InDips(), screen.Scale());
    if (!out.Ok()) return false;
    out.Backdrop();
    out.Draw(model.scene, {0, 0});
    return out.Save(path);
}

bool RenderPanels(const Screen& screen, const std::wstring& path) {
    Model m(screen);
    for (const auto& panel : m.panels.All()) m.desk->Open(*panel);
    m.Wait(0.5);
    const Size size = screen.InDips();
    const Point middle{std::round(size.w * 0.36f), std::round(size.h * 0.2f)};
    m.Carry(L"sample.settings", middle, true);
    // Folded up, in the right bottom corner.
    const Rect recorder = m.desk->BoundsOf(*m.panels.Find(L"sample.recorder"));
    m.time += 1;
    for (int i = 0; i < 2; ++i) {
        m.scene.PointerDown(recorder.Origin() + Point{90, 24});
        m.scene.PointerUp(recorder.Origin() + Point{90, 24});
    }
    m.Wait(0.5);
    m.Carry(L"sample.recorder", {size.w - 300, size.h - 60}, true);
    // Below the first one, nearly in line with it.
    const Rect above = m.desk->BoundsOf(*m.panels.Find(L"sample.settings"));
    m.Carry(L"sample.levels", {above.x + 4, above.Bottom() + kGap + 3}, false);
    return Save(m, screen, path);
}

bool RenderEmpty(const Screen& screen, const std::wstring& path) {
    Model m(screen);
    m.Wait(0.5);
    m.scene.PointerMove({kMargin + kRailWidth / 2, screen.InDips().h / 2});
    m.Wait(0.5);
    return Save(m, screen, path);
}

// ---- costs

// Runs the message loop for `ms` milliseconds. Every message that took longer than half a millisecond is noted.
void Pump(double ms, std::vector<double>* slow = nullptr) {
    const double end = measure::Milliseconds() + ms;
    for (double now = measure::Milliseconds(); now < end; now = measure::Milliseconds()) {
        MsgWaitForMultipleObjects(0, nullptr, FALSE, static_cast<DWORD>(std::ceil(end - now)), QS_ALLINPUT);
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            const double before = measure::Milliseconds();
            DispatchMessageW(&msg);
            const double took = measure::Milliseconds() - before;
            if (slow && took > 0.5) slow->push_back(took);
        }
    }
}

struct Hand {
    HWND window;
    float scale;
    Point at{};

    LPARAM Position() const {
        return MAKELPARAM(static_cast<short>(std::lround(at.x * scale)), static_cast<short>(std::lround(at.y * scale)));
    }
    void Down(Point p) {
        at = p;
        SendMessageW(window, WM_MOUSEMOVE, 0, Position());
        SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, Position());
    }
    void Up() { SendMessageW(window, WM_LBUTTONUP, 0, Position()); }
    // Round in circles, a move every 8 ms or so, as from a mouse that is polled 125 times a second.
    void Circle(int moves, float radius, std::vector<double>* took, std::vector<double>* between) {
        const Point middle = at;
        for (int i = 1; i <= moves; ++i) {
            const float angle = i * 0.05f;
            at = {middle.x + radius * std::sin(angle), middle.y + radius * (1 - std::cos(angle)) * 0.5f};
            const double before = measure::Milliseconds();
            SendMessageW(window, WM_MOUSEMOVE, MK_LBUTTON, Position());
            took->push_back(measure::Milliseconds() - before);
            Pump(7, between);
        }
    }
};

}  // namespace

std::optional<Screen> ParseScreen(const std::wstring& text) {
    Screen s;
    wchar_t rest = 0;
    if (swscanf_s(text.c_str(), L"%dx%d@%d%c", &s.width, &s.height, &s.dpi, &rest, 1) != 3) return std::nullopt;
    if (s.width < 200 || s.height < 200 || s.width > 16384 || s.height > 16384 || s.dpi < 96 || s.dpi > 480) return std::nullopt;
    return s;
}

bool RenderOverlay(const std::wstring& folder, const std::vector<Screen>& screens) {
    wchar_t full[MAX_PATH];
    if (!GetFullPathNameW(folder.c_str(), MAX_PATH, full, nullptr)) return false;
    SHCreateDirectoryExW(nullptr, full, nullptr);
    bool ok = true;
    for (const Screen& s : screens) {
        const std::wstring name = Fmt(L"%dx%d@%d.png", s.width, s.height, s.dpi);
        ok = RenderPanels(s, full + (L"\\overlay-" + name)) && ok;
        ok = RenderEmpty(s, full + (L"\\overlay-empty-" + name)) && ok;
    }
    return ok;
}

void TimeOverlay(Overlay& overlay, const Panels& panels, int count) {
    Desk& desk = overlay.GetDesk();
    // The hand below drags and double-clicks by itself. On a real panel it could land on the master volume or on
    // another output device: those are closed, and only the samples are touched.
    std::vector<Panel*> all;
    for (const auto& panel : panels.All()) {
        if (panel->Info().id.starts_with(kSamplePrefix)) all.push_back(panel.get());
        else desk.Close(*panel);
    }
    if (all.empty()) {
        Log(L"check: there are no sample panels to time; add --sample-panels");
        return;
    }
    for (Panel* panel : all) desk.Open(*panel);
    Pump(1000);
    measure::LogHeld(L"panels running, before the first opening");

    // Until Show returns everything is drawn and handed to DWM. `taken` is when DWM has it, for its next frame.
    std::vector<double> shown, ran, taken, whileShown;
    const std::shared_ptr<ui::Device> device = ui::Device::Get(ui::Renderer::Software);
    for (int i = 0; i < count; ++i) {
        const double ranBefore = measure::ThreadMilliseconds();
        const double start = measure::Milliseconds();
        overlay.Show();
        shown.push_back(measure::Milliseconds() - start);
        ran.push_back(measure::ThreadMilliseconds() - ranBefore);
        if (device->Compositor()) device->Compositor()->WaitForCommitCompletion();
        taken.push_back(measure::Milliseconds() - start);
        Pump(300, &whileShown);
        overlay.Hide();
        Pump(300);
        if (i == 0) measure::LogHeld(L"after the first opening");
        if (i == count / 2) measure::LogHeld(L"after half of the openings");
    }
    if (count > 0) Log(L"check: the first opening: %.2f ms until it was drawn, %.2f ms until DWM had it", shown.front(), taken.front());
    measure::LogTimes(L"opening, until everything is drawn", shown);
    measure::LogTimes(L"  the thread ran for", ran);
    measure::LogTimes(L"opening, until DWM has it", taken);
    measure::LogTimes(L"messages over 0.5 ms while it stands there", whileShown);
    measure::LogHeld(L"after the last opening");

    overlay.Show();
    Pump(500);
    const float scale = desk.On().Scale();
    Hand hand{overlay.Window(), scale};
    // The smallest change there is, to compare the opening with: DWM takes everything with its next frame, and while
    // the screen is locked or off it makes only a few a second.
    std::vector<double> least;
    hand.Down(desk.BoundsOf(*all.front()).Origin() + Point{60, 24});
    for (int i = 0; i < 20 && device->Compositor(); ++i) {
        Pump(100);
        hand.at.x += 3;
        const double start = measure::Milliseconds();
        SendMessageW(hand.window, WM_MOUSEMOVE, MK_LBUTTON, hand.Position());
        device->Compositor()->WaitForCommitCompletion();
        least.push_back(measure::Milliseconds() - start);
    }
    hand.Up();
    Pump(500);
    measure::LogTimes(L"moving a panel by a hair, until DWM has it", least);
    // Resizing first, while no panel lies on the corner of another.
    for (Panel* panel : all) {
        std::vector<double> took, between, folding;
        const Rect at = desk.BoundsOf(*panel);
        hand.Down({at.Right() + 2, at.Bottom() + 2});
        hand.Circle(250, 120, &took, &between);
        hand.Up();
        Pump(500);
        measure::LogTimes(L"resizing " + panel->Info().id + L", one move", took);
        measure::LogTimes(L"  other messages over 0.5 ms meanwhile", between);
        for (int i = 0; i < 4; ++i) {
            for (int click = 0; click < 2; ++click) {
                hand.Down(desk.BoundsOf(*panel).Origin() + Point{60, 24});
                hand.Up();
            }
            Pump(600, &folding);
        }
        measure::LogTimes(L"folding " + panel->Info().id + L", one frame", folding);
    }
    for (Panel* panel : all) {
        std::vector<double> took, between;
        const Rect at = desk.BoundsOf(*panel);
        hand.Down(at.Origin() + Point{60, 24});
        hand.Circle(250, 160, &took, &between);
        hand.Up();
        Pump(500);
        measure::LogTimes(L"dragging " + panel->Info().id + L", one move", took);
        measure::LogTimes(L"  other messages over 0.5 ms meanwhile", between);
    }
    overlay.Hide();
    Pump(1000);
    measure::LogHeld(L"put away");
    for (Panel* panel : all) desk.Close(*panel);
    Pump(1000);
    measure::LogHeld(L"with all panels closed");
    const double cpu = measure::CpuMilliseconds();
    Pump(10000);
    Log(L"check: CPU time in 10 s with nothing to do: %.1f ms", measure::CpuMilliseconds() - cpu);
    Log(L"check: done");
}

}  // namespace mixbar::overlay
