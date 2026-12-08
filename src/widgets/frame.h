// What there is round the view of a widget.
#pragma once

#include <functional>
#include <memory>

#include "ui/grip.h"
#include "ui/view.h"

namespace mixbar::widgets {

// The view, and behind it the body of a card if the user wants one. This is all there is in a window of its own.
class WidgetBody : public ui::View {
public:
    void SetContent(std::unique_ptr<ui::View> content);
    void SetBackground(bool background);
    // Of everything in it. For where the layer has to stay opaque because there is more on it.
    void SetOpacity(float opacity);

protected:
    void OnLayout() override;
    void Paint(ui::Canvas& canvas) override;
    void PaintOver(ui::Canvas& canvas) override;

private:
    bool background_ = false;
    float opacity_ = 1;
};

// A widget on the overlay, the root of a layer: it can be taken hold of anywhere, to move it, or by its edges, to resize
// it, and an outline says so. As with ui::PanelFrame, this only says what the user does.
class WidgetFrame : public ui::View {
public:
    WidgetFrame();

    WidgetBody& Body() const { return *body_; }
    void SetSelected(bool selected);
    // It is of no use any more, and stays to be seen while it fades.
    void Retire();

    // Taken hold of by these sides, or by all of it (0), until onDrop. Positions are the pointer's, in the window.
    std::function<void(unsigned sides, ui::Point pointer)> onGrab;
    std::function<void(ui::Point pointer)> onDrag;
    std::function<void()> onDrop;

protected:
    bool TakesPointer() const override { return !retired_; }
    View* HitTest(ui::Point p) override;
    ui::Cursor CursorAt(ui::Point p) const override;
    void OnAttached() override;
    void OnHoverChanged() override { Invalidate(); }
    void OnPress(const ui::PointerEvent& e) override;
    void OnDrag(const ui::PointerEvent& e) override;
    void OnRelease(const ui::PointerEvent&) override { OnCancel(); }
    void OnCancel() override;
    void OnReset() override { held_ = false; }
    void PaintOver(ui::Canvas& canvas) override;
    float PaintOutset() const override;

private:
    WidgetBody* body_;
    bool selected_ = false;
    bool retired_ = false;
    bool held_ = false;
    unsigned sides_ = 0;
};

}  // namespace mixbar::widgets
