#include "widgets/wave_view.h"

#include <algorithm>
#include <cmath>

#include "ui/canvas.h"
#include "ui/scene.h"
#include "ui/theme.h"

namespace mixbar::widgets {

// Pictures belong to a grid of times. A frame takes the next place on it when it comes after that, or just before:
// frames waver by a millisecond or so, and one that has been held up must not cost the one after it.
bool Pace::Due(double now) {
    constexpr double kEarly = 0.002;
    if (now < next_ - kEarly && now > next_ - 1) return false;
    next_ += period_;
    if (now > next_ || now < next_ - 1) next_ = now + period_;  // a pause, or the first one
    return true;
}

WaveView::~WaveView() = default;

void WaveView::SetLook(const WaveLook& look, bool accent) {
    look_ = look;
    accent_ = accent;
    stale_ = true;
    Invalidate();
}

void WaveView::SoundChanged() {
    stale_ = true;
    Invalidate();
    Begin();
}

void WaveView::OnAttached() {
    stale_ = true;
    Begin();
}

void WaveView::Begin() {
    if (!GetScene()) return;
    RequestFrame();
    LookLater();
}

void WaveView::Follow() {
    if (sound_->ring) sound_->wave.Follow(*sound_->ring, sound_->now());
    const bool quiet = IsQuiet();
    if (quiet == quiet_) return;
    quiet_ = quiet;
    if (onQuietChanged) onQuietChanged();
}

// Whether the next picture will be another one. When only silence is left in it, it will not; the dots that bars make
// of silence stand still then, too.
bool WaveView::Moves() const {
    const Wave& wave = sound_->wave;
    return sound_->ring && wave.QuietFor() < gone_ && !wave.SilentSince(wave.Edge() - WavePicture::SecondsIn(GetSize().w) * kCellsPerSecond);
}

void WaveView::OnFrame(double now) {
    if (!pace_.Due(now)) return RequestFrame();
    const std::weak_ptr<int> alive = alive_;
    Follow();  // which tells others, who may remove this view
    if (alive.expired() || !GetScene()) return;
    stale_ = true;
    Invalidate();
    if (Moves()) RequestFrame();
}

// Goes on beside the frames. A window that is not shown has none, and whether there is something to show it for is
// what has to be found out.
void WaveView::LookLater() {
    if (waiting_ || !sound_->ring) return;
    waiting_ = true;
    GetScene()->After(kLook, [this, alive = std::weak_ptr<int>(alive_)] {
        if (alive.expired()) return;
        waiting_ = false;
        if (!GetScene()) return;
        Follow();
        if (alive.expired() || !GetScene()) return;
        if (Moves()) RequestFrame();
        LookLater();
    });
}

void WaveView::Paint(ui::Canvas& canvas) {
    const ui::Rect all = canvas.Snap(LocalBounds());
    const int width = static_cast<int>(std::lround(all.w * canvas.Scale())), height = static_cast<int>(std::lround(all.h * canvas.Scale()));
    if (width <= 0 || height <= 0) return;

    Microsoft::WRL::ComPtr<ID2D1Device> device;
    canvas.D2D()->GetDevice(&device);
    if (!bitmap_ || device != device_ || width != pixels_.width || height != pixels_.height) {
        pixels_.width = width;
        pixels_.height = height;
        pixels_.data.resize(static_cast<size_t>(width) * height);
        bitmap_.Reset();
        device_ = device;
        const auto format = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
        if (FAILED(canvas.D2D()->CreateBitmap(D2D1::SizeU(width, height), nullptr, 0,
                                              D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, format), &bitmap_)))
            return;
        stale_ = true;
    }
    if (const ui::Color accent = ui::theme::Accent().bright; accent_ && look_.ink != accent) {
        look_.ink = accent;
        stale_ = true;
    }
    // A window paints once for each part of it that has to be drawn again.
    if (stale_) {
        picture_.Paint(sound_->wave, look_, canvas.Scale(), pixels_);
        if (FAILED(bitmap_->CopyFromMemory(nullptr, pixels_.data.data(), width * 4))) return;
        stale_ = false;
    }
    canvas.Image(bitmap_.Get(), all);
}

}  // namespace mixbar::widgets
