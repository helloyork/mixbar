// A panel in a scene without a window, opened, looked at, clicked on and read by tests.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "core/store.h"
#include "fake_sessions.h"
#include "overlay/panel.h"
#include "ui/controls.h"
#include "ui/panel_frame.h"
#include "ui/scroll.h"
#include "ui_stage.h"

struct PanelShell : FakeShell {
    void ToggleOverlay() override { ++toggled; }
    void ShowPanel(const std::wstring& id) override { shown.push_back(id); }
    int toggled = 0;
    std::vector<std::wstring> shown;
};

// What every panel is given.
struct PanelWorld {
    mixbar::Store settings, state;
    FakeNotices notices;
    PanelShell shell;
    mixbar::Services services{settings, state, notices, shell};
    std::shared_ptr<FakeSessions> sessions = std::make_shared<FakeSessions>();
};

class PanelBench {
public:
    explicit PanelBench(mixbar::Panel& panel) : panel_(panel), stage_(1, panel.Info().size) {}
    ~PanelBench() {
        Away();
        Close();
    }

    void Open() {
        panel_.Start();
        open_ = true;
    }
    void Close() {
        if (open_) panel_.Stop();
        open_ = false;
    }
    // Into sight and out of it, as the overlay does it.
    void Look() {
        layer_ = &stage_.Add({0, 0, panel_.Info().size.w, panel_.Info().size.h});
        auto& frame = layer_->SetRoot<mixbar::ui::PanelFrame>(mixbar::Tr(panel_.Info().title));
        auto view = panel_.CreateView(), bar = panel_.CreateBar();
        view_ = view.get();
        bar_ = bar.get();
        frame.SetContent(std::move(view));
        frame.SetBar(std::move(bar));
        stage_.scene.Layout();
        panel_.Refresh();
        stage_.scene.Layout();
    }
    void Away() {
        if (!layer_) return;
        panel_.DestroyView();
        stage_.scene.RemoveLayer(*layer_);
        layer_ = nullptr;
        view_ = bar_ = nullptr;
    }
    // Returns how many frames there were.
    int Run(double seconds) { return stage_.Run(seconds); }

    // ---- what it shows: in the panel, and after that on its title bar. The title and the buttons every panel has do
    // not count.

    std::vector<std::wstring> Texts() const {
        std::vector<std::wstring> all;
        All<mixbar::ui::Label>([&](const mixbar::ui::Label& l) { all.push_back(l.Text()); });
        return all;
    }
    bool Says(const std::wstring& part) const {
        for (const std::wstring& t : Texts())
            if (t.find(part) != std::wstring::npos) return true;
        return false;
    }
    // Whether something has this tip.
    bool HasTip(const std::wstring& tip) const {
        bool has = false;
        All<mixbar::ui::View>([&](const mixbar::ui::View& v) { has = has || v.Tip() == tip; });
        return has;
    }
    // The first words of each row, from the top, one after the other.
    std::wstring RowNames() const {
        std::wstring all;
        for (size_t i = 0; mixbar::ui::ListRow* row = Get<mixbar::ui::ListRow>(i); ++i) {
            bool first = true;
            Each<mixbar::ui::Label>(*row, [&](const mixbar::ui::Label& l) {
                if (first) all += l.Text();
                first = false;
            });
        }
        return all;
    }
    // The n-th visible control of a type, in the order of the tree.
    template <class T>
    T* Get(size_t n = 0) const {
        T* found = nullptr;
        All<T>([&](T& v) {
            if (!n--) found = &v;
        });
        return found;
    }
    void Click(const mixbar::ui::View& v) {
        stage_.scene.Layout();
        stage_.Click(v.WindowBounds().Center());
        stage_.scene.Layout();
    }
    void Point(const mixbar::ui::View& v) { stage_.scene.PointerMove(v.WindowBounds().Center()); }
    mixbar::ui::Stage& Scene() { return stage_; }
    // Whether anything has to be drawn since the last call.
    bool Drawn() {
        stage_.scene.Layout();
        const bool dirty = layer_ && !layer_->Dirty().Empty();
        if (layer_) layer_->ClearDirty();
        return dirty;
    }

private:
    template <class T, class F>
    void All(const F& f) const {
        if (view_) Each<T>(*view_, f);
        if (bar_) Each<T>(*bar_, f);
    }
    template <class T, class F>
    static void Each(mixbar::ui::View& v, const F& f) {
        if (!v.Visible()) return;
        if (T* t = dynamic_cast<T*>(&v)) f(*t);
        for (const auto& child : v.Children()) Each<T>(*child, f);
    }

    mixbar::Panel& panel_;
    mixbar::ui::Stage stage_;
    mixbar::ui::Layer* layer_ = nullptr;
    mixbar::ui::View* view_ = nullptr;
    mixbar::ui::View* bar_ = nullptr;
    bool open_ = false;
};
