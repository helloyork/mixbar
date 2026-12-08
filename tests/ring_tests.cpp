// The ring that holds the last seconds of a sound: wrapping around, reading while it is written, keeping
// in step with the clock, and drawing from it.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>
#include <vector>

#include "audio/ring.h"
#include "check.h"

using namespace mixbar::audio;

namespace {

constexpr Ticks kMs = kSecond / 1000;
constexpr Ticks kStart = 123'456'789'012;
constexpr size_t kPiece = kRate / 100;  // 10 ms, as Windows delivers

// Sound in which every frame says where it is. Floats hold whole numbers up to 2^24, which is enough here.
Frame Numbered(int64_t i) {
    return {static_cast<float>(i + 1), -static_cast<float>(i + 1)};
}

struct Player {
    Ring& ring;
    Ticks clock = kStart;
    int64_t next = 0;  // the number of the next frame played

    void Play(int pieces, bool broken = false) {
        std::vector<Frame> piece(kPiece);
        for (; pieces; --pieces) {
            for (Frame& f : piece) f = Numbered(next++);
            ring.Append(clock, piece.data(), piece.size(), broken);
            clock += 10 * kMs;
        }
    }
};

std::vector<Frame> ReadAll(const Ring& ring, int64_t from, size_t count, size_t* lost = nullptr) {
    std::vector<Frame> out(count, Frame{99, 99});
    const size_t n = ring.Read(from, out.data(), count);
    if (lost) *lost = n;
    return out;
}

bool SilentBetween(const std::vector<Frame>& v, size_t from, size_t to) {
    return std::all_of(v.begin() + from, v.begin() + to, [](Frame f) { return f == Frame{}; });
}

}  // namespace

TEST(RingGivesBackWhatWasWritten) {
    Ring ring(1, kStart);
    Player p{ring};
    p.Play(10);
    CHECK(ring.End() == 10 * static_cast<int64_t>(kPiece));
    size_t lost = 1;
    const std::vector<Frame> all = ReadAll(ring, 0, 10 * kPiece, &lost);
    CHECK(lost == 0);
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i] != Numbered(static_cast<int64_t>(i))) {
            CHECK(!"a frame is not the one that was written");
            break;
        }
}

TEST(RingIsSilentBeforeItsBeginningAndAfterItsEnd) {
    Ring ring(1, kStart);
    Player p{ring};
    p.Play(1);
    size_t lost = 1;
    const std::vector<Frame> v = ReadAll(ring, -100, kPiece + 200, &lost);
    CHECK(lost == 0);
    CHECK(SilentBetween(v, 0, 100));
    CHECK(v[100] == Numbered(0) && v[99 + kPiece] == Numbered(kPiece - 1));
    CHECK(SilentBetween(v, 100 + kPiece, v.size()));
    // Nothing of it in reach at all.
    CHECK(SilentBetween(ReadAll(ring, -500, 200), 0, 200));
    CHECK(SilentBetween(ReadAll(ring, 5000, 200), 0, 200));
}

TEST(RingWrapsAroundAndKeepsTheLastSeconds) {
    Ring ring(1, kStart);
    Player p{ring};
    for (int round = 0; round < 40; ++round) {  // 12 s through a ring of 1 s and its headroom
        p.Play(30);
        size_t lost = 1;
        const int64_t from = std::max<int64_t>(ring.End() - kRate, 0);
        const std::vector<Frame> v = ReadAll(ring, from, static_cast<size_t>(ring.End() - from), &lost);
        bool right = lost == 0;
        for (size_t i = 0; right && i < v.size(); ++i) right = v[i] == Numbered(from + static_cast<int64_t>(i));
        CHECK(right);
    }
}

TEST(RingSaysWhatHasBeenOverwritten) {
    Ring ring(1, kStart);
    Player p{ring};
    p.Play(1000);  // 10 s
    size_t lost = 0;
    const size_t asked = static_cast<size_t>(ring.End());
    const std::vector<Frame> v = ReadAll(ring, 0, asked, &lost);
    CHECK(lost > 0 && lost < asked);
    CHECK(asked - lost >= static_cast<size_t>(kRate));  // at least the second that was asked for
    CHECK(SilentBetween(v, 0, lost));
    CHECK(v[lost] == Numbered(static_cast<int64_t>(lost)));
    CHECK(v.back() == Numbered(static_cast<int64_t>(asked) - 1));
    ReadAll(ring, 0, 100, &lost);
    CHECK(lost == 100);
}

TEST(RingCanBeReadWhileItIsWritten) {
    // One thread writes as fast as it can, which is far faster than sound. Two others read all the while.
    // Whatever they are told is there has to be the sound of exactly that place.
    Ring ring(0.05, kStart);
    std::atomic<bool> done = false;
    std::atomic<int> wrong = 0;
    std::atomic<int64_t> whole = 0, overtaken = 0;
    const auto read = [&](size_t count, bool oldest) {
        std::vector<Frame> v(count);
        while (!done) {
            const int64_t end = ring.End();
            // Right behind the writer, or right in front of it, where it is about to overwrite.
            const int64_t from = oldest ? end - static_cast<int64_t>(2.05 * kRate) : end - static_cast<int64_t>(count);
            if (from < 0) continue;
            const size_t lost = ring.Read(from, v.data(), count);
            (lost ? overtaken : whole)++;
            for (size_t i = 0; i < count; ++i) {
                const Frame expected = i < lost ? Frame{} : Numbered((from + static_cast<int64_t>(i)) % 10'000'000);
                if (v[i] != expected) ++wrong;
            }
        }
    };
    std::thread behind(read, size_t{4000}, false), ahead(read, size_t{4000}, true);
    std::vector<Frame> piece(kPiece);
    int64_t next = 0;
    Ticks clock = kStart;
    for (int i = 0; i < 60'000 || ((whole == 0 || overtaken == 0) && i < 2'000'000); ++i) {
        for (Frame& f : piece) f = Numbered(next++ % 10'000'000);
        ring.Append(clock, piece.data(), piece.size(), false);
        clock += 10 * kMs;
    }
    done = true;
    behind.join();
    ahead.join();
    CHECK(wrong == 0);
    CHECK(whole > 0);
    CHECK(overtaken > 0);  // or the hard part was never tried
}

TEST(RingFillsGapsWithSilenceOfTheRightLength) {
    Ring ring(5, kStart);
    Player p{ring};
    p.Play(10);
    p.clock += 1500 * kMs;  // the device had nothing to play
    p.Play(10);
    CHECK(ring.End() == 1700 * kRate / 1000);
    const std::vector<Frame> v = ReadAll(ring, 0, static_cast<size_t>(ring.End()));
    const size_t stops = 10 * kPiece, starts = 1600 * kRate / 1000;
    CHECK(v[stops - 1] == Numbered(stops - 1));
    CHECK(SilentBetween(v, stops, starts));
    CHECK(v[starts] == Numbered(stops));
    CHECK(ring.PositionAt(kStart + 1600 * kMs) == static_cast<int64_t>(starts));
}

TEST(RingBeginsWithSilenceUntilTheFirstSound) {
    Ring ring(5, kStart);
    Player p{ring};
    p.clock = kStart + 700 * kMs;
    p.Play(1, true);
    CHECK(ring.End() == 710 * kRate / 1000);
    CHECK(SilentBetween(ReadAll(ring, 0, 700 * kRate / 1000), 0, 700 * kRate / 1000));
    CHECK(ReadAll(ring, 700 * kRate / 1000, 1)[0] == Numbered(0));
}

TEST(RingTearsNoHolesForWaveringTimes) {
    Ring ring(5, kStart);
    std::vector<Frame> piece(kPiece, Frame{0.5f, 0.5f});
    Ticks clock = kStart;
    for (int i = 0; i < 300; ++i) {
        ring.Append(clock + (i % 3 - 1) * 12 * kMs / 10, piece.data(), piece.size(), false);  // 1.2 ms early or late
        clock += 10 * kMs;
    }
    CHECK(ring.End() == 300 * static_cast<int64_t>(kPiece));
}

TEST(RingFollowsTheClockOfTheSoundCard) {
    // One that is slow by a hundredth of a percent delivers a little less than it should, every second. That
    // must not add up to a gap: the sound is whole.
    Ring ring(5, kStart);
    std::vector<Frame> piece(kPiece, Frame{0.5f, 0.5f});
    Ticks clock = kStart;
    for (int i = 0; i < 100 * 600; ++i) {  // ten minutes
        ring.Append(clock, piece.data(), piece.size(), false);
        clock += 10 * kMs + 10;
    }
    CHECK(ring.End() == 100 * 600 * static_cast<int64_t>(kPiece));
    CHECK(std::abs(ring.PositionAt(clock) - ring.End()) <= 1);  // now is now, not 60 ms later
}

TEST(RingFillsSmallGapsOnlyWhereSomethingBroke) {
    std::vector<Frame> piece(kPiece, Frame{0.5f, 0.5f});
    for (const bool broken : {false, true}) {
        Ring ring(5, kStart);
        ring.Append(kStart, piece.data(), piece.size(), broken);
        ring.Append(kStart + 18 * kMs, piece.data(), piece.size(), broken);  // 8 ms late
        CHECK(ring.End() == (broken ? 28 * kRate / 1000 : 20 * kRate / 1000));
    }
}

TEST(RingMadeLateIgnoresWhatIsOlder) {
    // What a device had left over from ten seconds ago, and then something new.
    Ring ring(5, kStart);
    std::vector<Frame> piece(kPiece, Frame{0.5f, 0.5f});
    for (int i = 0; i < 20; ++i) ring.Append(kStart - 10 * kSecond + i * 10 * kMs, nullptr, kPiece, false);
    CHECK(ring.End() == 0);
    CHECK(ring.PositionAt(kStart) == 0);
    ring.Append(kStart + 500 * kMs, piece.data(), piece.size(), false);
    CHECK(ring.End() == 510 * kRate / 1000);
}

TEST(RingSurvivesAGapLongerThanItself) {
    // The computer slept.
    Ring ring(1, kStart);
    Player p{ring};
    p.Play(100);
    p.clock += 9 * 3600 * kSecond;
    p.Play(10);
    const int64_t end = ring.End();
    CHECK(end == static_cast<int64_t>(9 * 3600 + 1) * kRate + 10 * static_cast<int64_t>(kPiece));
    size_t lost = 1;
    const std::vector<Frame> v = ReadAll(ring, end - kRate, kRate, &lost);
    CHECK(lost == 0);
    CHECK(SilentBetween(v, 0, kRate - 10 * kPiece));
    CHECK(v.back() == Numbered(110 * kPiece - 1));
    std::vector<Column> columns(100);
    ring.Envelope(p.clock, 1, columns.data(), columns.size());
    CHECK(columns[50] == Column{});
    CHECK(columns[99].high.left > 0);
}

TEST(RingOfAnotherLengthGoesOnWithWhatThereWas) {
    Ring before(2, kStart);
    Player p{before};
    p.Play(1000);  // 10 s: it has wrapped around several times
    for (const double seconds : {1.0, 2.0, 6.0}) {
        Ring ring(seconds, before);
        const int64_t kept = ring.End();
        CHECK(kept >= kRate * std::min(seconds, 2.0) && kept <= kRate * std::min(seconds, 4.0));
        // The same time is the same sound in both.
        CHECK(std::abs(ring.PositionAt(p.clock) - kept) <= 1);
        Player q{ring, p.clock, p.next};
        q.Play(50);
        const std::vector<Frame> all = ReadAll(ring, ring.End() - kRate, kRate);
        for (size_t i = 0; i < all.size(); ++i)
            if (all[i] != Numbered(q.next - kRate + static_cast<int64_t>(i))) {
                CHECK(!"a frame is missing or there twice where one ring took over from the other");
                break;
            }
    }
}

TEST(RingThatTakesOverKeepsTheTimeOfAPause) {
    // 0.5 s of sound, then nothing for a second, in which another ring takes over; then sound again.
    Ring before(5, kStart);
    Player p{before};
    p.Play(50);
    Ring ring(10, before);
    CHECK(ring.PositionAt(kStart) == 0);
    Player q{ring, p.clock + kSecond, p.next};
    q.Play(10);
    CHECK(ring.End() == kRate * 16 / 10);
    const std::vector<Frame> all = ReadAll(ring, 0, static_cast<size_t>(ring.End()));
    CHECK(all[0] == Numbered(0) && SilentBetween(all, kRate / 2, kRate * 3 / 2) && all[kRate * 3 / 2] == Numbered(kRate / 2));
    // One that has held nothing yet began when it began.
    Ring empty(5, kStart);
    CHECK(Ring(9, empty).End() == 0 && Ring(9, empty).PositionAt(kStart + kSecond) == kRate);
}

TEST(RingGoesOnBeingSilentWhenNothingComes) {
    Ring ring(5, kStart);
    Player p{ring};
    p.Play(100);
    // A piece or two that are late are not the end of the sound.
    CHECK(ring.EdgeAt(p.clock + 30 * kMs) == ring.End());
    CHECK(ring.EdgeAt(p.clock + 2 * kSecond) == 3 * kRate);
    std::vector<Frame> v(kRate);
    ring.Latest(p.clock, v.data(), v.size());
    CHECK(v.back() == Numbered(100 * kPiece - 1));
    ring.Latest(p.clock + kSecond / 2, v.data(), v.size());
    CHECK(v[0] == Numbered(kRate / 2));
    CHECK(SilentBetween(v, kRate / 2, kRate));
    ring.Latest(p.clock + 60 * kSecond, v.data(), v.size());
    CHECK(SilentBetween(v, 0, kRate));
}

TEST(RingMixesDownForOneChannel) {
    Ring ring(1, kStart);
    const Frame piece[4] = {{1, 0}, {0.5f, 0.5f}, {-1, 1}, {0, -0.5f}};
    ring.Append(kStart, piece, 4, false);
    float mono[6];
    ring.Latest(kStart, mono, 6);
    CHECK(mono[0] == 0 && mono[1] == 0);
    CHECK(mono[2] == 0.5f && mono[3] == 0.5f && mono[4] == 0 && mono[5] == -0.25f);
}

namespace {

// The envelope, worked out the slow way: frame by frame.
Column Slow(const Ring& ring, int64_t from, int64_t width) {
    const std::vector<Frame> v = ReadAll(ring, from, static_cast<size_t>(width));
    Column c{v[0], v[0]};
    for (const Frame f : v) {
        c.low = {std::min(c.low.left, f.left), std::min(c.low.right, f.right)};
        c.high = {std::max(c.high.left, f.left), std::max(c.high.right, f.right)};
    }
    return c;
}

}  // namespace

TEST(EnvelopeIsThatOfTheSound) {
    Ring ring(10, kStart);
    Ticks clock = kStart;
    unsigned seed = 1;
    std::vector<Frame> piece(kPiece);
    for (int i = 0; i < 1503; ++i) {
        for (Frame& f : piece) {
            seed = seed * 1103515245 + 12345;
            f = {static_cast<float>(seed >> 16 & 0x7fff) / 32768 - 0.5f, static_cast<float>(seed >> 8 & 0x7fff) / 32768 - 0.5f};
        }
        ring.Append(clock, piece.data(), piece.size(), false);
        clock += 10 * kMs;
    }
    // Narrow columns are read frame by frame and wide ones from the notes: both have to be right.
    for (const double seconds : {0.01, 0.2, 1.0, 3.7, 10.0}) {
        for (const size_t count : {7, 100, 801}) {
            std::vector<Column> columns(count);
            const double on = ring.Envelope(clock, seconds, columns.data(), count);
            const int64_t width = std::max<int64_t>(std::llround(seconds * kRate / static_cast<double>(count)), 1);
            CHECK(on >= 0 && on < 1);
            const int64_t last = ring.End() / width * width;
            bool same = true;
            for (size_t i = 0; i < count; ++i)
                same = same && columns[i] == Slow(ring, last - static_cast<int64_t>(count - i) * width, width);
            CHECK(same);
        }
    }
}

TEST(EnvelopeKeepsItsShapeWhileItMoves) {
    Ring ring(5, kStart);
    Player p{ring};
    p.Play(300);
    std::vector<Column> before(200), after(200);
    ring.Envelope(p.clock, 2, before.data(), before.size());  // 480 frames a column, as much as a piece
    p.Play(3);
    ring.Envelope(p.clock, 2, after.data(), after.size());
    CHECK(std::equal(after.begin(), after.end() - 3, before.begin() + 3));
}

TEST(EnvelopeOfNothingIsSilence) {
    Ring ring(5, kStart);
    std::vector<Column> columns(50, Column{{9, 9}, {9, 9}});
    ring.Envelope(kStart, 5, columns.data(), columns.size());
    CHECK(std::all_of(columns.begin(), columns.end(), [](const Column& c) { return c == Column{}; }));
    ring.Envelope(kStart + 100 * kSecond, 5, columns.data(), columns.size());
    CHECK(std::all_of(columns.begin(), columns.end(), [](const Column& c) { return c == Column{}; }));
    CHECK(ring.Envelope(kStart, 5, nullptr, 0) == 0);
}
