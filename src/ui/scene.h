// What one window shows: layers, each with a view tree on a surface of its own.
//
// A layer is what moves as a whole. DWM can slide it, fade it and scale it without anything being
// drawn again, so a panel of the overlay is a layer, and dragging it costs next to nothing. Inside a
// layer, views are drawn, and only the parts that changed.
//
// A Scene does not know about windows. The window (window.h) passes input in as plain calls and
// draws what the scene says has changed; tests do the first and look at the second.
//
// UI thread only.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "ui/dirty.h"
#include "ui/motion.h"
#include "ui/theme.h"
#include "ui/view.h"

namespace mixbar::ui {

class Layer {
public:
    // Scene::AddLayer makes these.
    Layer(Scene& scene, uint64_t id);

    Scene& GetScene() const { return scene_; }
    // The view that fills the layer. Layers start with a plain View; put the content in that, or make
    // the root something else.
    View& Root() const { return *root_; }
    template <class T, class... Args>
    T& SetRoot(Args&&... args) {
        auto root = std::make_unique<T>(std::forward<Args>(args)...);
        T& view = *root;
        ReplaceRoot(std::move(root));
        return view;
    }

    // Where it is in the window, in DIPs. Another position alone draws nothing again. This is also the
    // call for following the pointer: there at once, no animation.
    void SetBounds(const Rect& bounds);
    void SetPosition(Point at) { SetBounds({at.x, at.y, bounds_.w, bounds_.h}); }
    const Rect& Bounds() const { return bounds_; }  // where it is, or is on its way to
    Size Measure(Size available) { return root_->Measure(available); }  // the size its content wants

    // Room on the surface round the bounds, for a shadow. Nothing there takes the pointer.
    void SetOutset(float outset);
    float Outset() const { return outset_; }
    // How far outside the bounds the pointer is still on this layer, for edges that can be grabbed from outside.
    // The root is asked what is there (HitTest), as for any other point.
    void SetReach(float reach) { reach_ = reach; }

    // Run by DWM on its own clock, from wherever the layer is now. 0 seconds: at once.
    void MoveTo(Point at, float seconds, Curve curve = kEaseOut);
    void FadeTo(float opacity, float seconds, Curve curve = kEaseOut);
    void ScaleTo(float scale, float seconds, Curve curve = kEaseOut);
    void SetScaleOrigin(Point at);  // the point that stays where it is, in the layer's coordinates

    // A layer that is transparent, or on its way there, does not take the pointer in any case.
    void SetTakesPointer(bool takes) { takesPointer_ = takes; }

    // One colour all over and no views: what dims the screen behind an overlay. It costs a few pixels
    // whatever its size, where a drawn layer the size of a 4K screen costs 33 MB.
    void SetFill(Color color);
    const std::optional<Color>& Fill() const { return fill_; }

    // ---- For whoever draws the scene.

    uint64_t Id() const { return id_; }
    const Transition& X() const { return x_; }
    const Transition& Y() const { return y_; }
    const Transition& Opacity() const { return opacity_; }
    const Transition& ScaleFactor() const { return scale_; }
    Point ScaleOrigin() const { return scaleOrigin_; }
    unsigned ScaleOriginRevision() const { return scaleOriginRevision_; }
    const DirtyRegion& Dirty() const { return dirty_; }
    void ClearDirty() { dirty_.Clear(); }
    void InvalidateAll();
    // Paints what lies in `clip`, both in the layer's coordinates.
    void Paint(Canvas& canvas, const Rect& clip) { root_->PaintTree(canvas, clip); }

private:
    friend class Scene;
    friend class View;

    void ReplaceRoot(std::unique_ptr<View> root);
    void Invalidate(const Rect& area);
    bool Covers(Point p) const { return bounds_.Outset(reach_).Contains(p); }

    Scene& scene_;
    const uint64_t id_;
    std::shared_ptr<View> root_;
    Rect bounds_;
    float outset_ = 0, reach_ = 0;
    Transition x_, y_, opacity_{1}, scale_{1};
    Point scaleOrigin_;
    unsigned scaleOriginRevision_ = 1;
    bool takesPointer_ = true;
    std::optional<Color> fill_;
    DirtyRegion dirty_;
};

class Scene {
public:
    Scene();
    ~Scene();
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;

    // ---- What is in it.

    Layer& AddLayer();  // in front of the others
    // Safe at any time, like removing a view: also from a callback of something in the layer.
    void RemoveLayer(Layer& layer);
    void BringToFront(Layer& layer);
    const std::vector<std::shared_ptr<Layer>>& Layers() const { return layers_; }  // back to front
    Size GetSize() const { return size_; }
    float Scale() const { return scale_; }  // pixels per DIP

    // A press has landed on this layer, or on none of them (null). Comes before the view is told, so
    // that a panel can come to the front first.
    std::function<void(Layer*)> onPress;
    // A click beside all layers: pressed there and released there.
    std::function<void()> onClickAway;

    // Runs `fn` once, after this time. The window has a system timer only while something waits.
    using Timer = unsigned;
    Timer After(double seconds, std::function<void()> fn);
    void Cancel(Timer timer);  // also after it has run, or 0
    double Now() const { return clock ? clock() : 0; }

    // A list or a menu that belongs to the thing at `anchor` (in window coordinates). It opens below it,
    // or above when there is more room, stays inside the window, and is limited to the room there is.
    // While it is open nothing else takes the pointer, and a press outside closes it and does nothing
    // more. One at a time. `onClosed` is called when it closes, for whatever reason.
    Layer& OpenPopup(std::unique_ptr<View> content, const Rect& anchor, const Shadow& shadow,
                     std::function<void()> onClosed);
    void ClosePopup();
    Layer* Popup() const { return popup_; }

    // The tip of what the pointer rests on (View::SetTip) comes up by itself, and goes when the pointer does, or the
    // button or the mouse wheel is used. This is for whoever moves things about under a resting pointer.
    void HideTip();

    // A view that was pressed gives the pointer up while the button is still down: moves go to whatever
    // is under it, and the release comes there as OnDrop.
    void ReleasePointer(View& view);

    // ---- What a window tells it. Positions are in DIPs from the window's top left.

    void Resize(Size size, float scale);
    void PointerMove(Point at);
    void PointerDown(Point at);  // the left button
    void PointerUp(Point at);
    void PointerWheel(Point at, float notches, bool sideways = false);  // see PointerEvent
    void PointerLeave();   // the pointer is no longer on the window
    void PointerLost();    // the system took the mouse away in the middle of a press
    Cursor CurrentCursor() const;
    // Something moved under a pointer that did not: look again what it is on, with the next layout.
    void HoverMayHaveChanged() {
        hoverStale_ = true;
        Changed();
    }
    bool Captured() const { return captured_ != nullptr; }
    View* HoveredView() const { return hover_.empty() ? nullptr : hover_.front(); }

    // Arranges whatever needs it. Input does this by itself; a window does it before drawing.
    void Layout();
    // One step of everything that asked for a frame.
    void Frame();
    bool WantsFrame() const { return !frames_.empty(); }
    // Seconds until RunTimers has something to do; negative when nothing waits.
    double NextTimer() const;
    void RunTimers();

    // Something needs drawing, a frame or a timer that did not before. Called often, from anywhere:
    // take note and come back later.
    std::function<void()> onChanged;
    // The time in seconds, from any fixed start. The system's performance counter unless replaced.
    std::function<double()> clock;

private:
    friend class Layer;
    friend class View;

    void Changed() {
        if (onChanged) onChanged();
    }
    void RequestFrame(View& view);
    void LetGo(View& view);   // it no longer has the pointer
    void Forget(View& view);  // it is leaving the scene
    Layer* LayerAt(Point at) const;
    View* ViewAt(Point at) const;
    void Hover(View* view);
    void AimTip();
    void ShowTip();
    void TipChanged(View& view);
    void RefreshHover();
    PointerEvent EventFor(const View& view, Point at) const;

    std::vector<std::shared_ptr<Layer>> layers_;
    uint64_t nextLayer_ = 1;
    Size size_;
    float scale_ = 1;

    std::vector<View*> hover_;  // the view under the pointer, then its parents
    bool hoverStale_ = false;
    View* captured_ = nullptr;
    bool dropping_ = false;  // the button is down, and the view that was pressed gave the pointer up
    bool away_ = false;      // the button is down, and was pressed beside all layers
    bool pointerIn_ = false;
    Point pointer_;
    Point pressedAt_;
    double pressedTime_ = -1;
    int clicks_ = 0;
    // The view that took the last turn of the wheel keeps the next ones while the pointer rests, so a
    // list scrolling past does not hand the wheel to a slider that arrives under the pointer.
    View* wheel_ = nullptr;
    double wheelTime_ = 0;
    Point wheelAt_;

    View* tipped_ = nullptr;  // the view under the pointer that has a tip, shown or not
    Timer tipTimer_ = 0;      // until it is shown
    uint64_t tip_ = 0;        // the layer with the tip, or 0

    Layer* popup_ = nullptr;
    std::function<void()> popupClosed_;

    std::vector<View*> frames_, framesRunning_;
    struct Waiting {
        Timer id;
        double at;
        std::function<void()> fn;
    };
    std::vector<Waiting> timers_;
    Timer nextTimer_ = 1;
};

// Where a popup of this size goes (see OpenPopup).
Rect PlacePopup(Size popup, const Rect& anchor, Size window);

}  // namespace mixbar::ui
