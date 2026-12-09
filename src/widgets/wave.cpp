#include "widgets/wave.h"

#include <algorithm>
#include <cmath>

namespace mixbar::widgets {

namespace {

// Further apart than this, in cells, the clock and the picture have nothing to do with each other any more: the
// sound has begun anew after a pause, or the computer was asleep.
constexpr double kJump = 5;
// Smaller differences are made up for over about this long, which changes the speed by too little to see.
constexpr double kCatchUp = 2;  // seconds

constexpr double kLeastSigma = 1.5, kMostSigma = 12;  // cells

}  // namespace

float LevelOf(const audio::Frame* frames, size_t count) {
    if (!count) return 0;
    double left = 0, right = 0;
    for (size_t i = 0; i < count; ++i) {
        left += static_cast<double>(frames[i].left) * frames[i].left;
        right += static_cast<double>(frames[i].right) * frames[i].right;
    }
    return static_cast<float>(std::sqrt(2 * std::max(left, right) / static_cast<double>(count)));
}

float HeightOf(float level) {
    if (!(level >= kSilence)) return 0;  // nor what is not a number
    return std::min(1.0f, std::sqrt(level));
}

Wave::Wave(double seconds)
    : kept_(static_cast<int64_t>(std::ceil(seconds * kCellsPerSecond)) + 2 * kMostReach),
      heights_(static_cast<size_t>(kept_ + 2 * kMostReach)),
      smoothed_(heights_.size()) {
    SetSmoothing(0.4f);
}

void Wave::Restart() {
    started_ = false;
    next_ = 0;
    std::fill(heights_.begin(), heights_.end(), 0.0f);
    std::fill(smoothed_.begin(), smoothed_.end(), 0.0f);
}

void Wave::Hold(const std::vector<float>& heights, double edge) {
    Restart();
    started_ = true;
    next_ = static_cast<int64_t>(heights.size());
    for (int64_t cell = std::max<int64_t>(0, next_ - kept_); cell < next_; ++cell) Slot(heights_, cell) = heights[static_cast<size_t>(cell)];
    heard_ = static_cast<double>(next_);
    edge_ = edge + kBehind;
    Smooth(next_ - kept_, next_ + kMostReach);
}

void Wave::SetSmoothing(float smoothing) {
    const double sigma = kLeastSigma * std::pow(kMostSigma / kLeastSigma, std::clamp(smoothing, 0.0f, 1.0f));
    const int reach = std::min(static_cast<int>(std::ceil(sigma * 3)), kMostReach);
    std::vector<float> weights(static_cast<size_t>(reach) + 1);
    double sum = 0;
    for (int i = 0; i <= reach; ++i) sum += (i ? 2 : 1) * std::exp(-i * i / (2 * sigma * sigma));
    for (int i = 0; i <= reach; ++i) weights[i] = static_cast<float>(std::exp(-i * i / (2 * sigma * sigma)) / sum);
    if (weights == weights_) return;
    weights_ = std::move(weights);
    reach_ = reach;
    Smooth(next_ - kept_, next_ + kMostReach);
}

float& Wave::Slot(std::vector<float>& values, int64_t cell) const {
    const int64_t n = static_cast<int64_t>(values.size());
    return values[static_cast<size_t>(((cell % n) + n) % n)];
}

// Cells that have not come yet count as silence. When they come they only add to this.
void Wave::Smooth(int64_t from, int64_t to) {
    const auto height = [&](int64_t cell) { return cell >= next_ - kept_ && cell < next_ ? Slot(heights_, cell) : 0.0f; };
    for (int64_t cell = from; cell < to; ++cell) {
        float sum = height(cell) * weights_[0];
        for (int i = 1; i <= reach_; ++i) sum += (height(cell - i) + height(cell + i)) * weights_[i];
        Slot(smoothed_, cell) = std::min(sum, 1.0f);
    }
}

void Wave::FollowClock(double at, audio::Ticks now) {
    const double passed = started_ ? static_cast<double>(now - last_) / audio::kSecond : 0;
    const double expected = edge_ + passed * kCellsPerSecond;
    last_ = now;
    if (!started_ || std::fabs(at - expected) > kJump) edge_ = at;
    else edge_ = std::max(edge_, expected + (at - expected) * std::min(1.0, passed / kCatchUp));
}

void Wave::Follow(const audio::Ring& ring, audio::Ticks now) {
    const double at = static_cast<double>(ring.PositionAt(now)) / kCellFrames;
    const bool first = !started_;
    FollowClock(at, now);
    if (first) {
        started_ = true;
        heard_ = edge_;
    }

    const int64_t known = ring.End() / kCellFrames;  // only whole cells: a height is final
    if (known <= next_) return;
    const int64_t from = next_;
    // After a long pause the ring is full of silence, or we were not called for long. What is too old is not needed.
    next_ = std::max(next_, known - kept_);
    audio::Frame frames[kCellFrames];
    for (; next_ < known; ++next_) {
        ring.Read(next_ * kCellFrames, frames, kCellFrames);
        const float height = HeightOf(LevelOf(frames, kCellFrames));
        Slot(heights_, next_) = height;
        if (height > 0) heard_ = static_cast<double>(next_);
    }
    Smooth(std::max(from, known - kept_) - reach_, known + kMostReach);
}

float Wave::Smoothed(int64_t cell) const {
    if (cell < next_ - kept_ + kMostReach || cell >= next_ + kMostReach) return 0;
    return Slot(const_cast<std::vector<float>&>(smoothed_), cell);
}

float Wave::At(double moment) const {
    // The height of a cell is that of its middle.
    const double at = moment - 0.5, cell = std::floor(at);
    const float t = static_cast<float>(at - cell);
    const int64_t i = static_cast<int64_t>(cell);
    return Smoothed(i) * (1 - t) + Smoothed(i + 1) * t;
}

float Wave::Most(double from, double to) const {
    float most = std::max(At(from), At(to));
    for (int64_t i = static_cast<int64_t>(std::ceil(from - 0.5)); i + 0.5 < to; ++i) most = std::max(most, Smoothed(i));
    return most;
}

double Wave::QuietFor() const {
    return started_ ? std::max(0.0, edge_ - heard_) / kCellsPerSecond : 0;
}

}  // namespace mixbar::widgets
