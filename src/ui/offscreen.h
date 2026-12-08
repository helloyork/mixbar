// Scenes painted into a picture instead of a window, for looking at them without showing anything.
#pragma once

#include <memory>
#include <string>

#include "ui/canvas.h"
#include "ui/scene.h"

namespace mixbar::ui {

class Offscreen {
public:
    Offscreen(Size size, float scale);
    ~Offscreen();

    bool Ok() const { return canvas_ != nullptr; }
    Canvas& GetCanvas() { return *canvas_; }  // in DIPs from the top left

    // Something with light and dark in it, to see what shines through.
    void Backdrop();
    // The scene with its top left at `at`: layer by layer, each cut off where its surface ends, in the
    // software chain the windows use. Layers are drawn where they are going, not on the way.
    void Draw(Scene& scene, Point at);

    bool Save(const std::wstring& path);

private:
    const int width_, height_;
    std::shared_ptr<Device> device_;
    ComPtr<ID2D1DeviceContext> dc_;
    ComPtr<ID2D1Bitmap1> bitmap_;
    std::unique_ptr<Canvas> canvas_;
};

}  // namespace mixbar::ui
