// Values that move over time. Nothing here keeps a clock: the caller says what time it is, in
// seconds, so the same code serves animations we draw, animations DWM runs for us, and tests.
#pragma once

#include <algorithm>

namespace mixbar::ui {

// How a movement is spread over its time: f(s) = a s + b s^2 + c s^3 for s from 0 to 1, with
// f(1) = 1. A cubic because that is what DirectComposition evaluates on its own clock.
struct Curve {
    float a = 1, b = 0, c = 0;
    constexpr float At(float s) const { return s * (a + s * (b + s * c)); }
};
inline constexpr Curve kLinear{1, 0, 0};
inline constexpr Curve kEaseOut{3, -3, 1};  // fast off the mark, then settles: for what answers the user
inline constexpr Curve kEaseIn{0, 1, 0};    // slow to start: for what leaves by itself
// Like kEaseOut, but goes past the end by a little and comes back.
inline constexpr Curve kEaseOutBack{3.9f, -4.8f, 1.9f};

// value(t) = c0 + c1 t + c2 t^2 + c3 t^3 for t seconds from now, until `seconds`; then the target.
struct Cubic {
    float c0 = 0, c1 = 0, c2 = 0, c3 = 0;
    float seconds = 0;
};

// One value on its way from somewhere to somewhere.
class Transition {
public:
    explicit Transition(float value = 0) : from_(value), to_(value) {}

    // There at once.
    void Set(float value) {
        from_ = to_ = value;
        seconds_ = 0;
        ++revision_;
    }

    // Starts from wherever the value is at `now`, so a movement can be turned round half way.
    void To(float target, double now, float seconds, Curve curve = kEaseOut) {
        from_ = At(now);
        to_ = target;
        start_ = now;
        seconds_ = seconds;
        curve_ = curve;
        ++revision_;
    }

    float At(double now) const {
        if (!Moving(now)) return to_;
        return from_ + (to_ - from_) * curve_.At(static_cast<float>((now - start_) / seconds_));
    }
    float Target() const { return to_; }
    bool Moving(double now) const { return seconds_ > 0 && now < start_ + seconds_; }

    // What is left of the movement, as a polynomial that starts now. `seconds` is 0 when it is over.
    Cubic Rest(double now) const {
        if (!Moving(now)) return {to_, 0, 0, 0, 0};
        const float d = to_ - from_, t = seconds_;
        const float s = std::max(0.0f, static_cast<float>((now - start_) / seconds_));
        return {from_ + d * curve_.At(s), d * (curve_.a + s * (2 * curve_.b + 3 * curve_.c * s)) / t,
                d * (curve_.b + 3 * curve_.c * s) / (t * t), d * curve_.c / (t * t * t), t * (1 - s)};
    }

    // Goes up with every Set and To: tells the compositor's copy that it is out of date.
    unsigned Revision() const { return revision_; }

private:
    float from_, to_;
    double start_ = 0;
    float seconds_ = 0;
    Curve curve_ = kEaseOut;
    unsigned revision_ = 1;
};

}  // namespace mixbar::ui
