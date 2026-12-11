// The sound of every program: which sessions there are, whose they are, how loud, and changing that.
//
// Windows keeps a "session" for each process that plays on each output device, with a volume and a
// mute of its own; they are what the system's volume mixer shows. A person thinks of programs, so
// sessions come grouped by program as well.
//
// Reading the sessions takes several milliseconds, so it happens on a thread of its own, which exists
// only while something was asked for or somebody is subscribed. Everything here is called on the UI
// thread and answers there.
#pragma once

#include <windows.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "audio/levels.h"
#include "audio/programs.h"

struct ISimpleAudioVolume;

namespace mixbar::audio {

struct Session {
    // Names this session among the ones there are now.
    std::wstring instance;
    // What Windows files the volume and the mute under: the device, the executable and a number the
    // program may choose. A program that starts again gets the volume and mute it had, under the same
    // identifier but as another instance; and all instances running at once share the identifier.
    std::wstring identifier;
    std::wstring device;  // the output device's id
    DWORD pid = 0;        // 0 for the system sounds
    std::wstring path;    // the executable of `pid`
    bool system = false;  // the system sounds: notifications, the bell

    std::wstring program;         // Program::key of the program it belongs to
    DWORD owner = 0;              // the process that answers for `pid` (see OwnerOf); often `pid` itself
    std::wstring ownerPath;       // its executable
    std::wstring name;            // and what people call it
    std::vector<DWORD> helperOf;  // see HelperOf

    bool active = false;  // a stream is running in it, silent or not
    bool muted = false;
    float volume = 1;  // 0 to 1, relative to the device's volume
    // The loudest sample of the last few milliseconds, 0 to 1, as the program plays it: before `volume`
    // and `muted`. What is heard of it is peak * volume, or nothing.
    float peak = 0;
};

struct Program {
    std::wstring key;   // stays the same when the program restarts
    std::wstring name;  // "Google Chrome", "System sounds"
    std::wstring path;  // the executable, for its icon; empty for the system sounds
    DWORD pid = 0;      // the process that answers for its first session (Session::owner)
    bool system = false;
    std::vector<size_t> sessions;  // indexes into Listing::sessions

    bool active = false;  // one of its sessions is
    bool muted = false;   // all of its sessions are
    float volume = 0;     // of the loudest-set session
    float peak = 0;       // of the loudest session, before volume and mute
};

struct Listing {
    std::vector<Session> sessions;  // on every active output device; never our own (Mixbar's recording)
    std::vector<Program> programs;  // the system sounds last
    Target front;                   // with Read: the program behind the window that was asked about
    // The ticket of the last Apply that is already in this list. A list can be on its way while
    // something is being changed; whoever compares lists with what it did goes by this.
    uint64_t applied = 0;
};

// Groups sessions by their `program`. Pure.
std::vector<Program> GroupByProgram(const std::vector<Session>& sessions);

// The names Mixbar gives itself, to the system sounds and to a process whose file it cannot see, told again in the
// language spoken now: a session keeps the name it got when it was found, and the language may have changed since.
void RetellNames(std::vector<Session>& sessions);

// The sessions that stand for a program when someone says "mute this one": those of its executable,
// or, if it has none, those of its helpers. Indexes. Pure.
std::vector<size_t> SessionsOf(const Target& target, const std::vector<Session>& sessions);

// Whether a session is any part of the program's sound, its own or a helper's. Pure.
bool BelongsTo(const Target& target, const Session& session);

struct Change {
    std::wstring instance;  // a session that is gone by now is skipped
    std::optional<bool> muted;
    std::optional<float> volume;
};

// Something that goes on until it is destroyed. No callback comes after that.
class Subscription {
public:
    virtual ~Subscription() = default;
};

// An interface, so that what is decided over everybody's sound can be tested on sessions made up for
// the purpose.
class Sessions {
public:
    using Handler = std::function<void(const Listing&)>;
    virtual ~Sessions() = default;

    // The sessions as they are now, with current peaks. While somebody is subscribed this only reads
    // the meters of the sessions that are playing, and is cheap enough for every frame.
    virtual void Read(HWND front, Handler done) = 0;

    // Changes sessions, in order with everything else asked for. Returns the ticket that lists carry
    // in `applied` from then on. `done` gets the list with the changes in it; unless somebody is subscribed, what
    // others changed in the last moment may not be.
    virtual uint64_t Apply(std::vector<Change> changes, Handler done = {}) = 0;
    // The same, waiting for it: for the way out, when nothing can come back to the UI thread any more.
    // Nothing if it took longer than `ms`.
    virtual std::optional<Listing> ApplyAndWait(std::vector<Change> changes, DWORD ms) = 0;

    // Calls `changed` with the list now, and again each time a session appears, ends, starts or stops
    // playing or changes its volume or mute, and when a device comes or goes; also after every Apply.
    // Not for peaks, which change all the time: ask for those with Read.
    [[nodiscard]] virtual std::unique_ptr<Subscription> Subscribe(Handler changed) = 0;

    // Calls `heard` with what could be heard of the sessions: about every tenth of a second while something
    // can, and not at all while nothing can. The sessions' thread reads the meters by itself, some 30 times a
    // second and whenever a stream starts or stops, so a busy UI thread gets this late but misses nothing.
    // While no stream is running it reads nothing. Programs that take a device for themselves (exclusive mode)
    // play past these meters.
    [[nodiscard]] virtual std::unique_ptr<Subscription> SubscribeLevels(std::function<void(const Levels&)> heard) = 0;

    // Calls `ended` once when the process is gone, at once if it already is.
    [[nodiscard]] virtual std::unique_ptr<Subscription> WhenProcessEnds(DWORD pid, std::function<void()> ended) = 0;
};

std::shared_ptr<Sessions> OpenSessions();

// The process to record for a program: one that is playing, or else any that has a session. Not `exited`.
// 0 if there is none.
DWORD ProcessOf(const Listing& list, const std::wstring& program, DWORD exited);

// How every change gets to a session of Core Audio; here for tests. `limited`: LimitSessionsTo is in force. Without
// it, a Mixbar that runs for a check is refused (core/reach.h).
HRESULT ChangeSession(ISimpleAudioVolume& session, const Change& change, const std::wstring& name, bool limited);

// For checks on a computer somebody is using: from now on only programs inside this folder exist for
// Sessions. Nothing else is listed, so nothing else can be changed. Call before OpenSessions.
void LimitSessionsTo(const std::wstring& folder);

}  // namespace mixbar::audio
