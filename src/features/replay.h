// The replay buffer: while it runs, the last half minute of what the computer plays can be saved as a file.
//
// It runs between Start and Stop and at no other time. Its panel starts it by being open, so that nothing is
// ever recorded without the user knowing; the `replay.save` sector only saves, and while the buffer is not
// running it says so and leads to the panel.
//
// settings.json: replay.seconds is how much is kept (5 to 300, 30 without it), replay.folder where the files
// go (Mixbar in the user's music folder without it; a relative path is taken from the music folder).
#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "audio/capture.h"
#include "audio/sessions.h"
#include "features/feature.h"

namespace mixbar {

// What came of saving.
struct SavedReplay {
    enum class Outcome {
        Done,
        NotRunning,  // the buffer is off: there is nothing to save
        Nothing,     // it was turned on a moment ago
        Failed,      // see `error`
    } outcome = Outcome::NotRunning;
    std::wstring path;
    std::wstring folder;  // where it was to go, also when that failed; empty if there is no such place
    double seconds = 0;   // how much there is in the file
    bool silent = false;  // and all of it is silence
    DWORD error = ERROR_SUCCESS;
    std::wstring program;  // whose sound it is; empty for everything that played
};

// UI thread only; saving itself happens in the background. Virtual so that the panel can be tested without
// recording anything.
class Replay {
public:
    explicit Replay(Store& settings);
    virtual ~Replay();  // waits for files that are being written, so that none is cut short when Mixbar exits
    Replay(const Replay&) = delete;
    Replay& operator=(const Replay&) = delete;

    // Reads the settings and begins to record: everything, or one program, whose name goes into the names of
    // the files. Starting again, while it runs, changes what is different. With another length, what is held
    // stays, as much of it as fits. With another source the buffer begins anew, unless `sameProgram` says that this
    // is the program it was before, started again; what was held is then left over (see Leftover).
    virtual void Start(const audio::CaptureSource& source = {}, const std::wstring& program = {}, bool sameProgram = false);
    // It is turned on, but the program to be recorded is not there: nothing is recorded, and nothing held, until
    // whoever waits for the program calls Start. What was held of another source is left over, as with Start.
    virtual void Wait(const std::wstring& program);
    virtual void Stop();
    bool Running() const { return Now().running; }

    // Saves what was heard up to now. `done` is called on the UI thread; it is not called any more once the
    // Replay is gone. Recording goes on meanwhile, and so may other savings.
    virtual void Save(std::function<void(const SavedReplay&)> done = {});

    // What was held when the source was changed, if there is anything to hear in it. Choosing another source must not
    // be the end of what could have been saved a moment before. It is there until it is saved, dropped, or followed by
    // another, and not after Stop. Whoever changes sources drops it after a while: it takes as much memory as the
    // buffer itself.
    struct Leftover {
        std::wstring program;  // whose sound it is; empty for everything that played
        double seconds = 0;
        bool operator==(const Leftover&) const = default;
    };
    // Saves it, and reports as Save does. It is gone from State at once, and back if that failed.
    virtual void SaveLeftover();
    virtual void DropLeftover();

    // For the panel.
    struct State {
        bool running = false;
        bool waiting = false;                         // for `program`; see Wait
        std::chrono::system_clock::time_point since;  // when it was started
        double seconds = 0;                           // how much it keeps
        double held = 0;                              // how much of that it has by now
        audio::CaptureSource source;
        std::wstring program;
        audio::CaptureState capture;  // whether there is a device, and what is wrong if not
        int saving = 0;
        std::optional<SavedReplay> last;  // the latest to have ended; also after Stop
        std::optional<Leftover> leftover;
    };
    virtual State Now() const;
    // Calls `changed` whenever something other than `held` is different.
    [[nodiscard]] virtual std::unique_ptr<audio::Subscription> Subscribe(std::function<void()> changed);
    // The sound, for drawing it; null while it does not run.
    virtual std::shared_ptr<const audio::Ring> Sound() const { return capture_ ? capture_->Sound() : nullptr; }

private:
    struct Writing;
    // A stretch of sound that can be saved.
    struct Stretch {
        std::shared_ptr<const audio::Ring> sound;
        audio::Ticks until = 0;
        double seconds = 0;
        std::wstring program;
        SYSTEMTIME at{};  // `until`, on the clock
    };
    Stretch Held() const;  // needs capture_
    void Write(Stretch what, std::function<void(const SavedReplay&)> done);
    void Leave();  // what is held becomes what is left over
    void Changed();

    Store& settings_;
    std::unique_ptr<audio::Capture> capture_;
    State state_;
    std::optional<Stretch> left_;  // what state_.leftover describes
    const std::shared_ptr<Writing> writing_;  // shared with the background
    std::vector<std::weak_ptr<std::function<void()>>> watchers_;
    const std::shared_ptr<int> alive_ = std::make_shared<int>();
};

void RegisterReplay(Services& services, Actions& actions, std::shared_ptr<Replay> replay);

// For checks: RegisterReplay starts the buffer on this source, with no panel open. Call before it.
void StartReplayWithMixbar(const audio::CaptureSource& source);

// ---- The parts that need no sound card, for the tests.

double ReplaySeconds(const Store& settings);
// `chosen` is replay.folder, `music` the user's music folder. Empty if there is no such folder to be had.
std::wstring ReplayFolder(const std::wstring& chosen, const std::wstring& music);

// Saves the `seconds` before `when`, or what there is of them. Blocks, for as long as the disk takes.
SavedReplay SaveReplay(const audio::Ring& sound, audio::Ticks when, double seconds, const std::wstring& folder,
                       const std::wstring& what, const SYSTEMTIME& at);

// The length of a recording: "30 s", "1 min 20 s", "Less than 1 s". Such lengths are measured in frames: 29.99 s are 30.
std::wstring ReplayLength(double seconds);
wheel::Item ReplaySector(const Replay::State& state);
ui::Notice ReplayNotice(const SavedReplay& saved);

}  // namespace mixbar
