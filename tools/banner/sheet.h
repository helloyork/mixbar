// The picture the banner is drawn on: pixels that scenes are painted into at any scale, each layer on its own with its
// shadow, as the windows show them, with nothing behind them but what was drawn there before.
#pragma once

#include <d2d1_1.h>

#include <memory>
#include <string>

#include "ui/device.h"
#include "ui/scene.h"

class Sheet {
public:
    Sheet(int width, int height);
    ~Sheet();
    Sheet(const Sheet&) = delete;
    Sheet& operator=(const Sheet&) = delete;

    bool Ok() const { return ok_; }
    int Width() const { return width_; }
    int Height() const { return height_; }
    // For drawing on it directly, in pixels: the transform is the identity between calls.
    ID2D1DeviceContext* DC() const { return dc_.Get(); }
    mixbar::ui::Device& GetDevice() const { return *device_; }

    // The scene's layers, back to front, with the scene's (0, 0) at `origin` (in pixels; it need not be whole) and
    // `scale` pixels to a DIP. Each layer lands on a whole pixel, as a window's surface does.
    void Paint(mixbar::ui::Scene& scene, mixbar::ui::Point origin, float scale);
    // A PNG file, one pixel to one, with its middle at `center` (in pixels), on whole pixels.
    bool PlaceCentred(const std::wstring& png, mixbar::ui::Point center);

    // Writes it as a PNG with the corners cut round to `radius` pixels, transparent beyond. Nothing can be drawn after.
    bool Save(const std::wstring& path, float radius);

private:
    const int width_, height_;
    std::shared_ptr<mixbar::ui::Device> device_;
    mixbar::ui::ComPtr<ID2D1DeviceContext> dc_;
    mixbar::ui::ComPtr<ID2D1Bitmap1> bitmap_;
    bool ok_ = false;
    bool drawing_ = false;
};
