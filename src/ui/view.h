// The view tree: what is on a surface, as objects that stay.
//
// A View has a rectangle inside its parent, draws itself, and takes the pointer if it wants to. The
// tree is built once and then changed where something changes; each change marks what has to be
// drawn again and nothing else is. Nothing here knows about windows: a Scene (scene.h) holds the
// trees, takes the input as plain calls and says what needs drawing, so tests drive it directly.
//
//   auto& row = list.Add<Row>();
//   row.Add<Label>(L"Spotify").SetGrow(1);
//   auto& volume = row.Add<Slider>();
//   volume.onChange = [this](float v) { ... };
//
// Three rules hold for every view, so that panels can be written without thinking about them:
//  - Calling a setter never calls back. onChange and the like report what the user did, only.
//  - Anything may be removed at any time, also from inside its own callback, and so may its parents,
//    its layer and its window. What is removed while input or a frame is being handled stays in
//    memory until that is over; it just no longer belongs to anything, and calls on it do nothing.
//  - Positions are rounded to whole pixels during layout, so edges are sharp at every scale.
//
// UI thread only.
#pragma once

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "ui/geometry.h"
#include "ui/motion.h"

namespace mixbar::ui {

class Canvas;
class Layer;
class Scene;

enum class Cursor { Arrow, Hand, Move, SizeWE, SizeNS, SizeNWSE, SizeNESW };

struct PointerEvent {
    Point at;       // in the view's coordinates; outside its bounds when a drag has left it
    Point window;   // in the window's, which stay put when a drag moves the view itself
    int clicks = 1;  // 2 for the second press of a double click, and so on
    // For OnWheel: it was turned with Shift held, or is the wheel that goes to the sides. For what scrolls that way;
    // everything else leaves it to its parent.
    bool sideways = false;
};

// Where a view goes across its parent's direction (vertically in a Row, horizontally in a Column).
enum class Align { Auto, Stretch, Start, Center, End };

class View {
public:
    View() = default;
    virtual ~View();
    View(const View&) = delete;
    View& operator=(const View&) = delete;

    // ---- The tree. Later children are in front of earlier ones.

    template <class T, class... Args>
    T& Add(Args&&... args) {
        auto child = std::make_unique<T>(std::forward<Args>(args)...);
        T& view = *child;
        Insert(children_.size(), std::move(child));
        return view;
    }
    void Insert(size_t index, std::unique_ptr<View> child);
    void Remove(View& child);
    void RemoveAll();
    void MoveChild(size_t from, size_t to);  // keeps its hover, its press and everything else
    View* Parent() const { return parent_; }
    const std::vector<std::unique_ptr<View>>& Children() const { return children_; }
    bool IsWithin(const View* ancestor) const;  // is it, or is below it

    // ---- Layout, in DIPs.

    // A fixed size, or the size its content asks for where none is set.
    void SetWidth(float w);
    void SetHeight(float h);
    void SetSize(float w, float h);
    void SetMinWidth(float w);
    void SetMaxWidth(float w);
    void SetMaxHeight(float h);
    // Takes this share of the room the others leave in a Row or Column. 0: only what it needs.
    void SetGrow(float share);
    void SetAlign(Align align);
    void SetMargin(const Insets& margin);
    // An invisible view takes no room.
    void SetVisible(bool visible);

    float Grow() const { return grow_; }
    Align GetAlign() const { return align_; }
    const Insets& Margin() const { return margin_; }
    bool Visible() const { return visible_; }

    // The size it wants, given this much room. Margins are the parent's business.
    Size Measure(Size available);
    // The size it takes when it is to fill this much: all of it, unless it was given a size or a limit.
    float StretchedWidth(float room) const;
    float StretchedHeight(float room) const { return height_ >= 0 ? height_ : room; }
    void Arrange(const Rect& bounds);  // called by the parent, from OnLayout
    const Rect& Bounds() const { return bounds_; }
    Size GetSize() const { return {bounds_.w, bounds_.h}; }
    Rect LocalBounds() const { return {0, 0, bounds_.w, bounds_.h}; }
    // Something changed that may change sizes. Laid out again before the next drawing or input.
    void InvalidateLayout();

    // ---- Drawing.

    void Invalidate();                  // draw this view again
    void Invalidate(const Rect& area);  // or only a part of it

    // ---- State.

    // Disabling a view disables everything in it, and ends a drag that is going on there.
    void SetEnabled(bool enabled);
    bool Enabled() const;            // it and everything above it
    bool Hovered() const { return hovered_; }  // the pointer is on it or on something in it
    bool Pressed() const { return pressed_; }  // was pressed, and the button is still down

    // A few words that come up when the pointer rests on it: the name of a button that is only an icon, a name
    // that was cut short, an exact number. Never what somebody has to know to use the panel. The view must take the
    // pointer, or have something in it that does.
    void SetTip(std::wstring tip);
    const std::wstring& Tip() const { return tip_; }

    // ---- Where it is. A view that is in no scene has neither of these, and scale 1.

    Layer* GetLayer() const { return layer_; }
    Scene* GetScene() const;
    float Scale() const;  // pixels per DIP
    Point ToWindow(Point p) const;
    Rect WindowBounds() const;

    // ---- For those who write views.

    // Asks for one call of OnFrame at the compositor's next frame. An animation asks again from there
    // for as long as it moves; when nobody asks, there are no frames and nothing runs.
    void RequestFrame();

protected:
    // The size the content needs. The base class: room for its largest child.
    virtual Size OnMeasure(Size available);
    // Arranges the children; the view's own size is set. The base class: all fill it.
    virtual void OnLayout();

    // Draws in the view's own coordinates. Children are drawn after Paint and before PaintOver.
    virtual void Paint(Canvas&) {}
    virtual void PaintOver(Canvas&) {}
    // How far Paint draws outside the bounds (a glow, a thumb that sticks out, half the width of a line that
    // runs along an edge). Only what is within this is cleared the next time: the rest leaves crumbs.
    virtual float PaintOutset() const { return 0; }

    // Whether the pointer finds this view at all. What does not take it (text, pictures, layout) lets
    // it through to what is behind, normally its parent.
    virtual bool TakesPointer() const { return false; }
    virtual View* HitTest(Point p);  // the frontmost view at `p` that takes the pointer
    virtual Cursor CursorAt(Point) const { return Cursor::Arrow; }

    virtual void OnHoverChanged() {}             // Hovered() has just changed
    virtual void OnMove(const PointerEvent&) {}  // moved on it or on something in it, nothing pressed
    // A press captures the pointer: every move comes to OnDrag, wherever it goes, until one of
    // OnRelease, OnCancel (the system took the mouse away) and OnReset.
    virtual void OnPress(const PointerEvent&) {}
    virtual void OnDrag(const PointerEvent&) {}
    virtual void OnRelease(const PointerEvent&) {}
    virtual void OnCancel() {}
    // The button was pressed elsewhere, on something that then let go of the pointer (a drop-down that
    // opened its list), and released here.
    virtual void OnDrop(const PointerEvent&) {}
    // Positive is away from the user. Return false to leave it to the parent. High-resolution wheels
    // and touchpads send fractions of a notch.
    virtual bool OnWheel(const PointerEvent&, float notches) {
        (void)notches;
        return false;
    }

    virtual void OnFrame(double now) { (void)now; }
    // In a scene from now on.
    virtual void OnAttached() {}
    // Being removed, hidden or disabled, by itself or with something above it: forget a drag or
    // whatever else is under way. This can be in the middle of anybody's setter, so call nobody back.
    virtual void OnReset() {}

    // Nothing in it shows or is hit outside its bounds.
    void SetClips(bool clips) { clips_ = clips; }
    // Where the children's origin is, relative to this view's: how a scrolling view scrolls.
    virtual Point ContentOffset() const { return {}; }

    // Tells it and everything in it to forget what is under way (OnReset), and takes the pointer away from there.
    void Reset();

    double Now() const;  // the scene's clock, for transitions
    // Sends a value on its way and asks for the frames to show it. The view's OnFrame invalidates it and
    // asks for the next one while the value is Moving. No time at all when animations are turned off.
    void Animate(Transition& value, float to, float seconds, Curve curve = kEaseOut);

private:
    friend class Layer;
    friend class Scene;

    void Attach(Layer* layer);
    void Detach();
    void InvalidateLayoutBelow();
    void PaintTree(Canvas& canvas, Rect clip);
    Rect ToLayer(Rect r) const;  // clipped by everything above that clips

    View* parent_ = nullptr;
    Layer* layer_ = nullptr;
    std::vector<std::unique_ptr<View>> children_;

    Rect bounds_;
    float width_ = -1, height_ = -1, minWidth_ = 0, maxWidth_ = kUnbounded, maxHeight_ = kUnbounded;
    float grow_ = 0;
    Align align_ = Align::Auto;
    Insets margin_;
    std::wstring tip_;
    Size measuredFor_, desired_;
    bool measured_ = false;
    bool layoutDirty_ = true;

    bool visible_ = true;
    bool enabled_ = true;
    bool hovered_ = false;
    bool pressed_ = false;
    bool clips_ = false;
    bool framePending_ = false;
};

// Calls back through a copy, because the callback may replace or destroy the very function it runs in:
// a list that is refreshed binds its rows anew.
template <class F, class... Args>
void Call(const F& callback, Args&&... args) {
    if (!callback) return;
    const F copy = callback;
    copy(std::forward<Args>(args)...);
}

// While one of these exists, what is removed is kept (see the second rule above). Every entry into a
// Scene holds one; hold one yourself to call views' methods from outside of any.
class KeepRemoved {
public:
    KeepRemoved();
    ~KeepRemoved();
    KeepRemoved(const KeepRemoved&) = delete;
    KeepRemoved& operator=(const KeepRemoved&) = delete;

    // Destroys the object: now, or when the last KeepRemoved goes.
    static void Dispose(std::shared_ptr<void> object);
};

}  // namespace mixbar::ui
