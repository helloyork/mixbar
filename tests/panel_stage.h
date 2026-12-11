// A panel without the overlay: the same title bar and body round it, in a scene without a window, where time and
// the pointer are the caller's. For the tests of panels, and for tools/panels, which draws them.
#pragma once

#include <windows.h>

#include <memory>
#include <string>
#include <vector>

#include "core/store.h"
#include "fake_sessions.h"
#include "features/solo.h"
#include "overlay/panel.h"
#include "ui/controls.h"
#include "ui/layout.h"
#include "ui/panel_frame.h"
#include "ui/scene.h"
#include "ui/scroll.h"

// What every panel needs, with nothing behind it.
struct Surroundings {
    class Shell : public FakeShell {
    public:
        HWND Foreground() const override { return front; }
        HWND front = nullptr;
    };
    mixbar::Store settings, state;
    FakeNotices notices;
    Shell shell;
    mixbar::Services services{settings, state, notices, shell};
};

// Solo itself over made-up sessions, with a state.json of its own.
class SoloOver {
public:
    SoloOver(Surroundings& around, std::shared_ptr<FakeSessions> sessions) {
        wchar_t folder[MAX_PATH] = L"", file[MAX_PATH] = L"";
        GetTempPathW(MAX_PATH, folder);
        GetTempFileNameW(folder, L"mxb", 0, file);
        file_ = file;
        DeleteFileW(file);
        around.state.Load(file_);
        around.services.sectorsChanged = [] {};
        status = RegisterSolo(around.services, actions, std::move(sessions), [](const std::wstring&) { return true; });
    }
    ~SoloOver() {
        actions = {};
        DeleteFileW(file_.c_str());
    }
    mixbar::SectorAction& Sector() { return *actions.Find(L"solo"); }

    mixbar::Actions actions;
    std::shared_ptr<mixbar::SoloStatus> status;

private:
    std::wstring file_;
};

class PanelStage {
public:
    explicit PanelStage(mixbar::Panel& panel, float scale = 1) : PanelStage(panel, panel.Info().size, scale) {}
    PanelStage(mixbar::Panel& panel, mixbar::ui::Size size, float scale) : panel_(panel) {
        using namespace mixbar::ui;
        theme::SetAnimations(true);
        scene.clock = [this] { return time; };
        // Room round it for the shadow.
        scene.Resize({size.w + 2 * kRoom, size.h + 2 * kRoom}, scale);
        layer_ = &scene.AddLayer();
        auto& frame = layer_->SetRoot<PanelFrame>(mixbar::Tr(panel.Info().title));
        panel.Start();
        std::unique_ptr<View> view = panel.CreateView();
        content = view.get();
        frame.SetContent(std::move(view));
        std::unique_ptr<View> onBar = panel.CreateBar();
        bar = onBar.get();
        frame.SetBar(std::move(onBar));
        layer_->SetBounds({kRoom, kRoom, size.w, size.h});
        panel.Refresh();
        scene.Layout();
    }
    ~PanelStage() {
        Hide();
        panel_.Stop();
    }
    PanelStage(const PanelStage&) = delete;
    PanelStage& operator=(const PanelStage&) = delete;

    // As when the overlay is put away. The panel stays open.
    void Hide() {
        if (!content) return;
        panel_.DestroyView();
        content = bar = nullptr;
        scene.RemoveLayer(*layer_);
    }

    // One step of a thirtieth of a second: what the overlay and its window would do in that time.
    void Step() {
        time += 1 / 30.0;
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        if (scene.NextTimer() == 0) scene.RunTimers();
        if (content && panel_.Info().refresh > 0 && time - refreshed_ >= panel_.Info().refresh) {
            refreshed_ = time;
            panel_.Refresh();
        }
        if (scene.WantsFrame()) scene.Frame();
        scene.Layout();
    }
    void Run(double seconds) {
        for (const double end = time + seconds; time < end;) Step();
    }

    void Click(mixbar::ui::Point at) {
        scene.PointerMove(at);
        scene.PointerDown(at);
        scene.PointerUp(at);
        scene.Layout();
    }
    void Click(const mixbar::ui::View& view) { Click(view.WindowBounds().Center()); }

    static constexpr float kRoom = 46;
    mixbar::ui::Scene scene;
    mixbar::ui::View* content = nullptr;  // what the panel made
    mixbar::ui::View* bar = nullptr;      // and for its title bar, if anything
    double time = 1;

private:
    mixbar::Panel& panel_;
    mixbar::ui::Layer* layer_ = nullptr;
    double refreshed_ = 0;
};

// The views of this class in the tree that can be seen, in the order they are drawn.
template <class T>
std::vector<T*> FindViews(mixbar::ui::View& in) {
    std::vector<T*> found;
    if (T* view = dynamic_cast<T*>(&in)) found.push_back(view);
    for (const auto& child : in.Children()) {
        if (!child->Visible()) continue;
        const std::vector<T*> more = FindViews<T>(*child);
        found.insert(found.end(), more.begin(), more.end());
    }
    return found;
}
// The first of them, or null.
template <class T>
T* FindView(mixbar::ui::View& in) {
    const std::vector<T*> all = FindViews<T>(in);
    return all.empty() ? nullptr : all.front();
}

// Every text that can be seen, in that order.
inline std::vector<std::wstring> Texts(mixbar::ui::View& in) {
    std::vector<std::wstring> texts;
    for (const mixbar::ui::Label* l : FindViews<mixbar::ui::Label>(in))
        if (!l->Text().empty()) texts.push_back(l->Text());
    return texts;
}
inline bool Says(mixbar::ui::View& in, const std::wstring& text) {
    for (const std::wstring& t : Texts(in))
        if (t.find(text) != std::wstring::npos) return true;
    return false;
}
