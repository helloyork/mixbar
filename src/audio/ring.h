// The last seconds of a sound: one thread writes it as it comes, any number of others read it meanwhile.
//
// Nobody waits for anybody. The writer overwrites the oldest sound whether or not somebody is reading it;
// a reader notices afterwards that this happened and says so.
//
// The ring also keeps the sound in step with the clock. Windows delivers nothing at all while a device has
// nothing to play, and drops sound when it has to. Every piece comes with the time it belongs to, and what
// is missing between two pieces is filled with silence, so that a second in here is a second on the clock.
// Where the sound stops altogether there is no piece to show the gap; a reader then says what time it is
// and gets silence up to there.
//
// No Windows in here: the tests make up the pieces and the times.
#pragma once

#include <cstddef>
#include <cstdint>

#include <atomic>
#include <memory>

namespace mixbar::audio {

// Everything recorded is kept in one format, whatever the device plays in, so that a recording can go on
// when the device or its format changes. Windows converts.
constexpr int kRate = 48000;

struct Frame {
    float left = 0, right = 0;
    bool operator==(const Frame&) const = default;
};

// The lowest and the highest sample of a stretch of sound, for drawing it as a waveform.
struct Column {
    Frame low, high;
    bool operator==(const Column&) const = default;
};

// Time as Core Audio stamps sound with it: the performance counter in units of 100 ns.
using Ticks = int64_t;
constexpr Ticks kSecond = 10'000'000;

class Ring {
public:
    // Holds at least this many seconds. `begin` is the time of position 0: from then on there is sound in
    // here, and be it silence.
    Ring(double seconds, Ticks begin);
    // Goes on from where another one is: begins with the last `seconds` it has, frame by frame, and the next
    // piece follows on that. For keeping more or less of a sound from now on without losing what is held.
    Ring(double seconds, const Ring& before);

    // ---- The one thread that writes.

    // Sound that began at `at`; null for silence. Pieces normally follow each other without a gap, but
    // their times waver by a millisecond or so, and a hole torn into steady sound because of that would be
    // heard. So a gap only counts from 20 ms up, or from 2 ms up if something is known to be `broken`:
    // Windows says so, or the source has been opened anew.
    void Append(Ticks at, const Frame* frames, size_t count, bool broken);

    // ---- Any thread.

    // Positions count frames from `begin`. They may lie before the beginning or after the end.
    int64_t End() const { return end_.load(std::memory_order_acquire); }  // after the last frame written
    int64_t PositionAt(Ticks time) const;
    // Where the sound is now, for drawing: at its end, or further on if nothing has come for so long that
    // there is nothing to come.
    int64_t EdgeAt(Ticks now) const;

    // Copies `count` frames from this position on, with silence where there is no sound (before the beginning,
    // after the end). Returns how many of them, counted from the first, have been overwritten already: these
    // are silent too. Allocates nothing.
    size_t Read(int64_t from, Frame* out, size_t count) const;

    // The newest `count` frames. Cheap enough for every picture drawn, as is Envelope.
    void Latest(Ticks now, Frame* out, size_t count) const;
    void Latest(Ticks now, float* mono, size_t count) const;

    // The last `seconds` as a waveform of `count` columns, the newest last. Columns begin at multiples of
    // their width, so a sound keeps its shape while it moves across the picture. Returns by how much of a
    // column, 0 to 1, the sound has gone on since the last one: for moving the picture smoothly.
    double Envelope(Ticks now, double seconds, Column* out, size_t count) const;

private:
    // Per block of frames, the ring keeps the lowest and highest sample, so that drawing half a minute does not
    // mean going through a million frames.
    static constexpr int64_t kBlock = 64;

    void Write(const Frame* frames, int64_t count);
    void Include(Column* column, int64_t from, int64_t to) const;  // frame by frame

    const int64_t capacity_;  // a multiple of kBlock
    // A Frame each, as one number, so that a reader never gets the left of one and the right of another. All
    // access is through atomic_ref, relaxed; `end_` and `claimed_` put it in order. Memory that has not been
    // written to costs nothing yet, which is why these are not arrays of atomics: those would be set to zero.
    const std::unique_ptr<uint64_t[]> frames_;
    const std::unique_ptr<uint64_t[]> blocks_;  // low and high of each block, once it is complete

    std::atomic<int64_t> end_ = 0;      // everything before this has been written
    std::atomic<int64_t> claimed_ = 0;  // everything before this has been, or is about to be
    // The time of position 0 as the latest piece has it. It moves a little all the time, because the clock
    // of a sound card and that of the computer do not agree exactly.
    std::atomic<Ticks> origin_;

    Column block_;  // the writer's: the block it is in
};

}  // namespace mixbar::audio
