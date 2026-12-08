// A Scene without a window, and a clock that moves when told to: what the ui tests work on.
#pragma once

#include <cmath>
#include <string>
#include <vector>

#include "ui/layout.h"
#include "ui/scene.h"
#include "ui/theme.h"

namespace mixbar::ui {

struct Stage {
    Scene scene;
    double time = 100;
    int changes = 0;  // calls of onChanged

    explicit Stage(float scale = 1, Size size = {400, 300}) {
        theme::SetAnimations(true);
        scene.clock = [this] { return time; };
        scene.onChanged = [this] { ++changes; };
        scene.Resize(size, scale);
    }

    Layer& Add(const Rect& bounds) {
        Layer& layer = scene.AddLayer();
        layer.SetBounds(bounds);
        return layer;
    }

    void Click(Point at) {
        scene.PointerDown(at);
        scene.PointerUp(at);
    }

    // What a window does: frames while they are wanted, timers when they are due. Returns how many frames.
    int Run(double seconds) {
        int frames = 0;
        for (const double end = time + seconds; time < end;) {
            time += 0.01;
            if (scene.NextTimer() == 0) scene.RunTimers();
            if (scene.WantsFrame()) {
                scene.Frame();
                ++frames;
            }
            scene.Layout();
        }
        return frames;
    }

    void Drawn() {
        scene.Layout();
        for (auto& layer : scene.Layers()) layer->ClearDirty();
    }
    bool Still() const { return !scene.WantsFrame() && scene.NextTimer() < 0; }
};

// Takes the pointer and writes down what happens to it.
class Probe : public View {
public:
    explicit Probe(float w = -1, float h = -1) { SetSize(w, h); }
    std::vector<std::string> log;
    Point last;         // of the last event, in its own coordinates
    Point lastWindow;
    int clicks = 0;
    bool takesWheel = false;
    float wheel = 0;

    bool Did(const char* what) const {
        for (const std::string& l : log)
            if (l == what) return true;
        return false;
    }

protected:
    bool TakesPointer() const override { return true; }
    void OnHoverChanged() override { log.push_back(Hovered() ? "enter" : "leave"); }
    void OnMove(const PointerEvent& e) override { Note("move", e); }
    void OnPress(const PointerEvent& e) override { Note("press", e); }
    void OnDrag(const PointerEvent& e) override { Note("drag", e); }
    void OnRelease(const PointerEvent& e) override { Note("release", e); }
    void OnCancel() override { log.push_back("cancel"); }
    void OnReset() override { log.push_back("reset"); }
    void OnDrop(const PointerEvent& e) override { Note("drop", e); }
    bool OnWheel(const PointerEvent& e, float notches) override {
        Note("wheel", e);
        wheel += notches;
        return takesWheel;
    }

private:
    void Note(const char* what, const PointerEvent& e) {
        log.push_back(what);
        last = e.at;
        lastWindow = e.window;
        clicks = e.clicks;
    }
};

inline bool Near(float a, float b, float by = 0.001f) { return std::fabs(a - b) <= by; }
// On the edge of a pixel at this scale.
inline bool OnPixel(float dips, float scale) { return Near(dips * scale, std::round(dips * scale), 0.01f); }

}  // namespace mixbar::ui
