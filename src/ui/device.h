// The chain everything is drawn and composed with: Direct3D under Direct2D under DirectComposition.
//
// There is one for software and one for the GPU, shared by all windows that draw the same way, made
// when the first needs it and gone when the last lets go. Either can be lost at any time (a driver
// update, a GPU reset); whoever draws calls Ready first and rebuilds its own things when Generation
// has moved on.
//
// UI thread only.
#pragma once

#include <d2d1_1.h>
#include <d3d11_4.h>
#include <dcomp.h>
#include <wrl/client.h>

#include <functional>
#include <map>
#include <memory>
#include <tuple>
#include <vector>

#include "ui/pixels.h"
#include "ui/theme.h"

namespace mixbar::ui {

using Microsoft::WRL::ComPtr;

enum class Renderer {
    // WARP. For nearly everything: DWM composes on the GPU either way, and this keeps the GPU's driver out
    // of the process (measured on an NVIDIA GPU: 50 MB and 70 threads). A waveform of 400 by 120 DIPs at
    // 60 frames a second takes 4 to 11% of one core here and 5 to 9% with the GPU.
    Software,
    // The GPU that uses the least power, so a laptop's discrete one can sleep. For what draws large areas
    // all the time. Making the chain takes 200 ms or more. WARP when there is no GPU.
    Hardware,
};

class Device : public std::enable_shared_from_this<Device> {
public:
    static std::shared_ptr<Device> Get(Renderer renderer);
    explicit Device(Renderer renderer) : renderer_(renderer) {}
    ~Device();

    // Builds the chain if there is none, or if it has been lost. Costs nothing when it is there. False:
    // nothing can be drawn at the moment.
    bool Ready();
    // Drops the chain: drawing with it failed.
    void Lose();
    // Another number means another chain: nothing made with the last one may be used.
    unsigned Generation() const { return generation_; }
    // Gives back what drawing has left behind for the next time. For when a window hides.
    void Trim();

    // Tells when the GPU has gone while nobody was drawing, so that a window that is standing still can
    // draw itself again. The token is any address; null `lost` to stop.
    void Watch(const void* token, std::function<void()> lost);

    IDCompositionDesktopDevice* Compositor() const { return dcomp_.Get(); }
    ID2D1Device* D2D() const { return d2d_.Get(); }

    // ---- For Canvas: made once for each chain.

    ID2D1SolidColorBrush* Brush(ID2D1DeviceContext* dc);
    ID2D1LinearGradientBrush* Gradient(ID2D1DeviceContext* dc, Color from, Color to);
    ID2D1Bitmap1* Bitmap(ID2D1DeviceContext* dc, const std::shared_ptr<const Pixels>& pixels);
    // The shadow of a rounded box whose sides are 2 * insideX + 1 and 2 * insideY + 1 pixels, with
    // `margin` pixels round it: stretched in the middle, the shadow of any larger box.
    ID2D1Bitmap1* ShadowTile(ID2D1DeviceContext* dc, int radius, float sigma, int margin, int insideX, int insideY);

private:
    bool Build();
    void WatchForRemoval();

    const Renderer renderer_;
    unsigned generation_ = 1;
    ComPtr<ID3D11Device> d3d_;
    ComPtr<ID2D1Device> d2d_;
    ComPtr<IDCompositionDesktopDevice> dcomp_;

    struct Waiter {
        std::weak_ptr<Device> device;
        unsigned generation;
    };
    HANDLE removed_ = nullptr;  // set by Direct3D when the GPU goes
    HANDLE wait_ = nullptr;
    std::unique_ptr<Waiter> waiter_;
    DWORD removedCookie_ = 0;
    std::vector<std::pair<const void*, std::function<void()>>> watchers_;

    ComPtr<ID2D1SolidColorBrush> brush_;
    std::map<std::tuple<float, float, float, float, float, float, float, float>, ComPtr<ID2D1LinearGradientBrush>> gradients_;
    struct Copy {
        std::weak_ptr<const Pixels> source;
        ComPtr<ID2D1Bitmap1> bitmap;
    };
    std::map<const Pixels*, Copy> bitmaps_;
    struct Tile {
        std::vector<uint8_t> quarter;  // how dark, for one corner; kept when the bitmap goes, being most of the work
        ComPtr<ID2D1Bitmap1> bitmap;
    };
    std::map<std::tuple<int, float, int, int, int>, Tile> shadows_;
};

}  // namespace mixbar::ui
