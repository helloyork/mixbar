// The outside of a panel: a body with a title bar, by which it is moved, folded up and closed, and edges by
// which it is resized.
//
// The frame is the root of a layer, and only says what the user does with it. Whoever owns the layer decides
// where it goes, sets its bounds while it is dragged, and calls GlideTo for what follows by itself.
//
//   Layer& layer = scene.AddLayer();
//   auto& frame = layer.SetRoot<PanelFrame>(L"应用音量", 0xE9E9);  // which also gives the layer the room it needs
//   frame.SetContent(std::make_unique<List>());
//   layer.SetBounds({40, 40, 380, 420});
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "ui/controls.h"
#include "ui/layout.h"

namespace mixbar::ui {

class PanelFrame : public Card {
public:
    static constexpr float kTitleHeight = 48;  // all of a panel that is folded up

    PanelFrame(std::wstring title, wchar_t glyph);

    // What is under the title bar, in all the room there is.
    void SetContent(std::unique_ptr<View> content);
    // The content is of no use any more. It stays to be seen while the panel folds up or fades, but nothing
    // reaches it.
    void RetireContent();

    // Folded up: the chevron points the other way, and only the width can be changed. The height is the owner's.
    void SetCollapsed(bool collapsed);
    bool Collapsed() const { return collapsed_; }

    // Takes the layer there. Another place alone is DWM's work. Another size is drawn in each frame; the content
    // has its larger size all the way and is covered or uncovered, not squeezed.
    void GlideTo(const Rect& bounds, float seconds);
    // Where the layer would have arrived, at once.
    void EndGlide();

    // The panel was taken hold of by these sides, or by the title bar (0), and is dragged until onDrop. Positions are
    // the pointer's, in the window. A drag that the system breaks off is dropped where it is.
    std::function<void(unsigned sides, Point pointer)> onGrab;
    std::function<void(Point pointer)> onDrag;
    std::function<void()> onDrop;
    std::function<void()> onCollapse;  // the chevron, or a double click on the title bar
    std::function<void()> onClose;

    unsigned SidesAt(Point p) const;  // by which sides a press there takes hold of the panel, in its own coordinates

protected:
    View* HitTest(Point p) override;
    Cursor CursorAt(Point p) const override;
    void OnAttached() override;
    void OnPress(const PointerEvent& e) override;
    void OnDrag(const PointerEvent& e) override;
    void OnRelease(const PointerEvent& e) override;
    void OnCancel() override;
    void OnReset() override;
    void OnFrame(double now) override;

private:
    class Body;

    void Arrived();

    Divider* divider_;
    Body* body_;
    IconButton* chevron_;
    bool collapsed_ = false;
    bool held_ = false;    // between onGrab and onDrop
    unsigned sides_ = 0;   // it is held by these
    Rect from_, to_;       // of a glide that changes the size
    Transition way_;       // 0 at `from_`, 1 at `to_`
    bool gliding_ = false;
};

}  // namespace mixbar::ui
