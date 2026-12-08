// A panel without the overlay: the same title bar and body round it, in a scene without a window, where time and
// the pointer are the caller's. For the tests of panels, and for tools/panels, which draws them.
#pragma once

#include <windows.h>

#include <memory>
#include <string>
#include <vector>

#include "core/store.h"
#include "fake_sessions.h"
#include "overlay/panel.h"
#include "ui/controls.h"
#include "ui/layout.h"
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
        layer_->SetOutset(theme::kPanelShadow.Extent());
        auto& card = layer_->SetRoot<Card>();
        auto& header = card.Add<Row>(10.0f);
        header.SetPadding({16, 0, 8, 0});
        header.SetHeight(48);
        header.Add<Icon>(panel.Info().glyph, 16.0f, theme::Accent().bright);
        header.Add<Label>(panel.Info().title, TextStyle::Title).SetGrow(1);
        header.Add<IconButton>(wchar_t(0xE70E), 12.0f);
        header.Add<IconButton>(wchar_t(0xE8BB), 10.0f);
        card.Add<Divider>();
        panel.Start();
        std::unique_ptr<View> view = panel.CreateView();
        content = view.get();
        view->SetGrow(1);
        card.Insert(card.Children().size(), std::move(view));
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
        content = nullptr;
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
