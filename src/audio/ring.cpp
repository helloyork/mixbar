#include "audio/ring.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace mixbar::audio {

namespace {

constexpr Ticks kMillisecond = kSecond / 1000;
constexpr Ticks kGap = 20 * kMillisecond, kBrokenGap = 2 * kMillisecond;

// Kept on top of what was asked for, so that whoever copies all of it has this long before the writer
// gets to the part being copied.
constexpr double kHeadroom = 2;

// How far behind the clock the end may be before the sound counts as having stopped. Pieces come every
// 10 ms, some of them late.
constexpr int64_t kStopped = kRate * 150 / 1000;

static_assert(sizeof(Frame) == sizeof(uint64_t));

void Store(uint64_t& slot, Frame f) {
    std::atomic_ref<uint64_t>(slot).store(std::bit_cast<uint64_t>(f), std::memory_order_relaxed);
}
Frame Load(uint64_t& slot) {
    return std::bit_cast<Frame>(std::atomic_ref<uint64_t>(slot).load(std::memory_order_relaxed));
}

Ticks Duration(int64_t frames) {
    return frames * kSecond / kRate;
}

void Widen(Column* c, Frame low, Frame high) {
    c->low = {std::min(c->low.left, low.left), std::min(c->low.right, low.right)};
    c->high = {std::max(c->high.left, high.left), std::max(c->high.right, high.right)};
}

int64_t Capacity(double seconds, int64_t block) {
    const int64_t frames = std::llround((seconds + kHeadroom) * kRate);
    return (frames + block - 1) / block * block;
}

}  // namespace

Ring::Ring(double seconds, Ticks begin)
    : capacity_(Capacity(seconds, kBlock)),
      frames_(std::make_unique_for_overwrite<uint64_t[]>(static_cast<size_t>(capacity_))),
      blocks_(std::make_unique_for_overwrite<uint64_t[]>(static_cast<size_t>(capacity_ / kBlock * 2))),
      origin_(begin) {}

Ring::Ring(double seconds, const Ring& before) : Ring(seconds, 0) {
    // Not quite all the other one has: its oldest is about to be overwritten.
    const int64_t safe = before.capacity_ - std::llround(kHeadroom / 2 * kRate);
    const int64_t from = std::max<int64_t>(before.End() - std::min<int64_t>(std::llround(seconds * kRate), safe), 0);
    int64_t at = from;
    Frame part[4096];
    // The other one is being written to meanwhile. What comes while this is copying is copied too.
    while (const int64_t left = before.End() - at) {
        const size_t n = static_cast<size_t>(std::min<int64_t>(left, std::size(part)));
        before.Read(at, part, n);
        Write(part, static_cast<int64_t>(n));
        at += static_cast<int64_t>(n);
    }
    origin_ = before.origin_.load(std::memory_order_relaxed) + Duration(from);
}

void Ring::Append(Ticks at, const Frame* frames, size_t count, bool broken) {
    const int64_t n = static_cast<int64_t>(count);
    int64_t end = end_.load(std::memory_order_relaxed);
    // A device that has gone quiet leaves its last silence lying about until it plays again. To a ring made
    // in between, that is from before its time.
    if (end == 0 && at + Duration(n) <= origin_.load(std::memory_order_relaxed)) return;
    const Ticks gap = at - (origin_.load(std::memory_order_relaxed) + Duration(end));
    if (gap > (broken ? kBrokenGap : kGap)) {
        Write(nullptr, gap * kRate / kSecond);
        end = end_.load(std::memory_order_relaxed);
    }
    Write(frames, n);
    origin_.store(at - Duration(end), std::memory_order_relaxed);
}

void Ring::Write(const Frame* frames, int64_t count) {
    int64_t at = end_.load(std::memory_order_relaxed);
    const int64_t end = at + count;
    // Readers have to see this before anything is overwritten: they look at it after they have copied.
    claimed_.store(end, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    if (!frames && count > capacity_) {  // a long silence: only the last of it will be left
        at = end - capacity_;
        block_ = {};
    }
    int64_t slot = at % capacity_;
    for (; at < end; ++at) {
        const Frame f = frames ? *frames++ : Frame{};
        Store(frames_[slot], f);
        if (slot % kBlock == 0) block_ = {f, f};
        else Widen(&block_, f, f);
        if (++slot % kBlock == 0) {
            const int64_t block = slot / kBlock - 1;
            Store(blocks_[block * 2], block_.low);
            Store(blocks_[block * 2 + 1], block_.high);
        }
        if (slot == capacity_) slot = 0;
    }
    end_.store(end, std::memory_order_release);
}

int64_t Ring::PositionAt(Ticks time) const {
    const Ticks since = time - origin_.load(std::memory_order_relaxed);
    return since >= 0 ? since * kRate / kSecond : -(-since * kRate / kSecond);
}

int64_t Ring::EdgeAt(Ticks now) const {
    const int64_t end = End(), at = PositionAt(now);
    return at - end > kStopped ? at : end;
}

size_t Ring::Read(int64_t from, Frame* out, size_t count) const {
    const int64_t to = from + static_cast<int64_t>(count), end = End();
    const int64_t first = std::clamp(std::max<int64_t>(end - capacity_, 0), from, to);
    const int64_t last = std::clamp(end, first, to);
    std::fill(out, out + (first - from), Frame{});
    if (first < last) {
        int64_t slot = first % capacity_;
        for (Frame* f = out + (first - from); f != out + (last - from); ++f) {
            *f = Load(frames_[slot]);
            if (++slot == capacity_) slot = 0;
        }
    }
    std::fill(out + (last - from), out + count, Frame{});
    // What the writer has got to meanwhile may be newer sound than was asked for.
    std::atomic_thread_fence(std::memory_order_acquire);
    const int64_t oldest = std::max<int64_t>(claimed_.load(std::memory_order_relaxed) - capacity_, 0);
    if (oldest > first) std::fill(out + (first - from), out + (std::clamp(oldest, first, last) - from), Frame{});
    return oldest > std::max<int64_t>(from, 0) ? static_cast<size_t>(std::min(oldest, to) - from) : 0;
}

void Ring::Latest(Ticks now, Frame* out, size_t count) const {
    Read(EdgeAt(now) - static_cast<int64_t>(count), out, count);
}

void Ring::Latest(Ticks now, float* mono, size_t count) const {
    Frame part[256];
    int64_t at = EdgeAt(now) - static_cast<int64_t>(count);
    while (count) {
        const size_t n = std::min(count, std::size(part));
        Read(at, part, n);
        for (size_t i = 0; i < n; ++i) *mono++ = (part[i].left + part[i].right) / 2;
        at += static_cast<int64_t>(n);
        count -= n;
    }
}

void Ring::Include(Column* column, int64_t from, int64_t to) const {
    for (int64_t slot = from % capacity_; from < to; ++from) {
        const Frame f = Load(frames_[slot]);
        Widen(column, f, f);
        if (++slot == capacity_) slot = 0;
    }
}

double Ring::Envelope(Ticks now, double seconds, Column* out, size_t count) const {
    if (!count) return 0;
    const int64_t width = std::max<int64_t>(std::llround(seconds * kRate / static_cast<double>(count)), 1);
    const int64_t edge = std::max<int64_t>(EdgeAt(now), 0), end = End();
    const int64_t oldest = std::max<int64_t>(end - capacity_, 0);
    int64_t from = (edge / width - static_cast<int64_t>(count)) * width;
    for (size_t i = 0; i < count; ++i, from += width) {
        const int64_t a = std::max(from, oldest), b = std::min(from + width, end);
        // Silence is a line through the middle, so a column that is partly silent has that in it.
        if (a >= b) {
            out[i] = {};
            continue;
        }
        const Frame first = Load(frames_[a % capacity_]);
        out[i] = {first, first};
        if (b - a < width) Widen(&out[i], {}, {});
        if (width < 2 * kBlock) {
            Include(&out[i], a, b);
            continue;
        }
        // Whole blocks from the notes about them, and the frames at either end one by one.
        const int64_t wholeFrom = (a + kBlock - 1) / kBlock * kBlock, wholeTo = b / kBlock * kBlock;
        if (wholeFrom >= wholeTo) {
            Include(&out[i], a, b);
            continue;
        }
        Include(&out[i], a, wholeFrom);
        for (int64_t at = wholeFrom; at < wholeTo; at += kBlock) {
            const int64_t block = at % capacity_ / kBlock;
            Widen(&out[i], Load(blocks_[block * 2]), Load(blocks_[block * 2 + 1]));
        }
        Include(&out[i], wholeTo, b);
    }
    return static_cast<double>(edge % width) / static_cast<double>(width);
}

}  // namespace mixbar::audio
