// A waveform on the screen: draws while there is something to see move, at most 60 times a second, and otherwise only
// looks now and then whether there is sound again.
#pragma once

#include <d2d1_1.h>
#include <wrl/client.h>

#include <functional>
#include <memory>
#include <utility>

#include "audio/ring.h"
#include "ui/pixels.h"
#include "ui/view.h"
#include "widgets/wave.h"
#include "widgets/wave_picture.h"

namespace mixbar::widgets {

// Lets through as many of the compositor's frames as make `rate` a second, as evenly as they allow. A monitor with
// this rate keeps all of them, also when some come late.
class Pace {
public:
    explicit Pace(double rate) : period_(1 / rate) {}
    bool Due(double now);

private:
    const double period_;
    double next_ = 0;
};

// The sound and what has been made of it. It outlives the view: the next one goes on where this one was.
struct WaveSound {
    static constexpr double kSeconds = 70;  // as many as fit across a monitor 4200 DIPs wide

    explicit WaveSound(std::function<audio::Ticks()> clock) : now(std::move(clock)) {}

    const std::function<audio::Ticks()> now;  // audio::Now, except in tests
    Wave wave{kSeconds};
    // Read a little at a time, so one or two seconds are enough. Null while there is nothing to listen to.
    std::shared_ptr<const audio::Ring> ring;
};

class WaveView : public ui::View {
public:
    // Silence counts as such after this long: shorter than that are the rests in music.
    static constexpr double kQuiet = 2;

    explicit WaveView(std::shared_ptr<WaveSound> sound) : sound_(std::move(sound)), quiet_(IsQuiet()) {}
    ~WaveView() override;

    // `accent`: in the system's accent colour, whatever that is at the time, and not in look.ink.
    void SetLook(const WaveLook& look, bool accent = false);
    // Whether it goes away in silence, which somebody else sees to. This then stops moving once it is `seconds` into
    // the silence, when it can no longer be seen.
    void SetGone(double seconds) { gone_ = seconds; }
    // The ring or the smoothing is another one.
    void SoundChanged();

    bool Quiet() const { return quiet_; }
    std::function<void()> onQuietChanged;

protected:
    void Paint(ui::Canvas& canvas) override;
    void OnFrame(double now) override;
    void OnAttached() override;

private:
    static constexpr double kRate = 60;    // pictures a second
    static constexpr double kLook = 0.1;   // seconds between looks for sound

    bool IsQuiet() const { return !sound_->ring || sound_->wave.QuietFor() > kQuiet; }
    void Begin();
    void Follow();
    bool Moves() const;
    void LookLater();

    const std::shared_ptr<WaveSound> sound_;
    WaveLook look_;
    bool accent_ = false;
    double gone_ = 1e9;
    bool quiet_;
    Pace pace_{kRate};
    bool waiting_ = false;  // to look for sound
    std::shared_ptr<int> alive_ = std::make_shared<int>(0);

    WavePicture picture_;
    ui::Pixels pixels_;
    bool stale_ = true;  // the pixels are not those of the wave as it is now
    Microsoft::WRL::ComPtr<ID2D1Device> device_;  // that the bitmap belongs to
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> bitmap_;
};

}  // namespace mixbar::widgets
