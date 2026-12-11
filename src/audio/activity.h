// Which programs were heard, and when: what the panels Sound history and Live sources show.
//
// Activity records while somebody wants it and forgets everything when nobody does any more. It only knows
// levels, never the sound itself. What counts as a sound, what is one sound and what are two, and who is the
// loudest is decided by ActivityRecord, which is fed with levels and a clock and nothing else.
//
// What is "heard" is explained at Level in levels.h: the volume and mute of the program count, and so does
// the mute of the device, but not the volume of the device.
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "audio/levels.h"
#include "audio/sessions.h"

namespace mixbar::audio {

// All times are MeterClock(), in milliseconds.

struct Sound {
    double from = 0, to = 0;
    float loudest = 0;   // 0 to 1, as Level::heard
    bool going = false;  // has not ended; `to` is then the last reading, a moment ago
};

struct ProgramActivity {
    std::shared_ptr<const Source> source;  // who; source->program is the key to recognise it by
    std::vector<Sound> sounds;  // those that reach into the last minute, whole, oldest first
    // While it is sounding, which a short pause does not end:
    bool sounding = false;
    float loudness = 0;  // smoothed, 0 to 1
    double since = 0;    // without a longer pause. Not before ActivitySnapshot::recordingSince
    bool steady = false;  // for long by now
};

struct ActivitySnapshot {
    double now = 0;
    double recordingSince = 0;  // what was before that, nobody knows
    // Who made a sound in the last minute. First the one whose last sound began last: after a ding that is the
    // program that went ding, even if music has been playing all along.
    std::vector<ProgramActivity> programs;
    // Who is sounding now, loudest first. Indexes into `programs`.
    std::vector<size_t> loudest;
};

struct ActivityRules {
    double window = 60000;  // how far back sounds are kept
    double join = 500;      // a pause up to this long is part of a sound
    // Silent for longer than this, a program is no longer sounding. Longer than `join`, so that the pauses in
    // speech and between two beeps of an alarm do not start the count again.
    double pause = 2000;
    double steady = 10000;  // sounding for this long is a steady source of noise
    double smooth = 800;    // the time over which loudness is averaged; 20 dB less take 3 s to sink in
    float overtake = 1.41f;  // how much louder than the one above it a program must be to take its place: 3 dB
};

// The thinking part. Pure: the time is what it is told.
class ActivityRecord {
public:
    explicit ActivityRecord(double now, ActivityRules rules = {}) : rules_(rules), began_(now), advanced_(now) {}

    void Add(const Levels& levels);
    ActivitySnapshot Look(double now);

private:
    struct Program {
        std::shared_ptr<const Source> source;
        std::vector<Sound> sounds;  // ended; in order of time, more than `join` apart
        bool sounded = false;  // since it was last silent for longer than `pause`: from `since` to `last`
        double since = 0, last = 0;
        float heard = 0;  // the loudest since `power` was brought up to date
        double power = 0;
    };
    // A session that is audible now.
    struct Voice {
        Program* program = nullptr;
        double from = 0, last = 0;
        float loudest = 0, heard = 0;
    };

    void Hear(Program& p, const Level& level);
    void End(const Voice& v, double at);
    void Join(std::vector<Sound>& sounds, Sound s) const;
    void Advance(double now);

    ActivityRules rules_;
    double began_, advanced_;
    std::map<std::wstring, Program> programs_;  // by key; they stay where they are
    std::map<uint32_t, Voice> voices_;          // by Track::session
    std::vector<Program*> loudest_;
};

// The recorder. UI thread only.
class Activity {
public:
    explicit Activity(std::shared_ptr<Sessions> sessions);
    ~Activity();

    // Records from the first of these until the last is destroyed; they all share one record. `changed` is
    // called after something was heard, at most about ten times a second. When nothing is, the past still
    // moves on: a panel that shows it looks once a second or so by itself.
    [[nodiscard]] std::unique_ptr<Subscription> Record(std::function<void()> changed = {});

    bool Recording() const;
    ActivitySnapshot Look() const;  // empty while nobody records

private:
    struct State;
    class User;
    std::shared_ptr<State> state_;
};

}  // namespace mixbar::audio
