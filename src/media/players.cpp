#include "media/players.h"

#include <windows.h>
#include <process.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <utility>

#include "core/log.h"
#include "core/reach.h"
#include "core/ui_thread.h"
#include "media/app_name.h"

namespace mixbar::media {

namespace {

namespace control = winrt::Windows::Media::Control;
namespace streams = winrt::Windows::Storage::Streams;
using Manager = control::GlobalSystemMediaTransportControlsSessionManager;
using Session = control::GlobalSystemMediaTransportControlsSession;
using Status = control::GlobalSystemMediaTransportControlsSessionPlaybackStatus;
using namespace std::chrono_literals;

// How long a player or the system may take to answer before they count as not answering.
constexpr auto kPatience = 2s;
// The first state waits this long for every player to say what it is playing, so that it arrives whole.
// After that it goes out without the ones that have not answered.
constexpr auto kFirstState = 250ms;
// No cover is this large; something else is.
constexpr uint64_t kMaxCover = 16 * 1024 * 1024;

// What about a player has to be read again.
enum News : unsigned { kPiece = 1, kPlayback = 2, kTimeline = 4 };

// What it plays, as far as that takes an answer from the player itself.
struct Piece {
    std::wstring title, artist, album;
    std::shared_ptr<const Cover> cover;
};

struct Request {
    Command command = Command::PlayPause;
    Milliseconds position{0};
    bool named = false;    // meant for `player`; otherwise for whatever Target says
    PlayerRef player;
    std::wstring chosen;
    Players::Done done;
};

// What the UI thread and the system's callbacks leave for the worker thread. Nobody holds the lock for
// longer than it takes to put something in or take it out.
struct Mail {
    bool listChanged = false;                // players came or went, or the system's choice is another
    std::map<uint64_t, unsigned> news;       // News bits by Tracked::serial
    std::map<uint64_t, Piece> pieces;        // answers, by Tracked::serial
    std::deque<Request> requests;
    bool resend = false;                     // somebody subscribed who has not been told anything yet
    bool watched = false;                    // somebody is subscribed
    bool covers = false;                     // somebody is subscribed who wants covers
    bool coversWanted = false;               // and that is new

    bool Anything() const {
        return listChanged || resend || coversWanted || !news.empty() || !pieces.empty() || !requests.empty();
    }
};

struct Mailbox {
    std::mutex lock;
    std::condition_variable wake;
    Mail mail;
    bool running = false;  // there is a worker, and it will look at the mail again before it ends
    bool stop = false;

    // The worker's own, kept here because they have to outlive it: the names of programs, which take a
    // while to find, and the last Tracked::serial, so that an answer that comes in after its worker
    // has ended cannot be taken for an answer to the next one.
    std::map<std::wstring, std::wstring> names;
    uint64_t lastSerial = 0;

    template <typename F>
    void Put(F&& put) {
        {
            std::lock_guard<std::mutex> hold(lock);
            put(mail);
        }
        wake.notify_one();
    }
};

}  // namespace

// The UI thread's side.
struct Players::Hub : std::enable_shared_from_this<Hub> {
    struct Subscriber {
        Detail detail;
        std::function<void(const State&)> changed;
    };
    std::map<int, Subscriber> subscribers;
    int lastId = 0;
    State state;
    std::wstring chosen;
    std::function<bool(const std::wstring&)> visible;
    std::shared_ptr<Mailbox> box = std::make_shared<Mailbox>();
    HANDLE thread = nullptr;  // the latest worker

    ~Hub() {
        if (thread) CloseHandle(thread);
    }

    template <typename F>
    void Put(F&& put) {
        bool covers = false;
        for (const auto& [id, s] : subscribers) covers |= s.detail == Detail::Covers;
        bool start = false;
        box->Put([&](Mail& mail) {
            mail.watched = !subscribers.empty();
            mail.coversWanted |= covers && !mail.covers;
            mail.covers = covers;
            put(mail);
            if (!box->running && (mail.watched || !mail.requests.empty())) start = box->running = true;
        });
        if (start) Start();
    }

    void Start();

    void Tell(int id) {
        const auto it = subscribers.find(id);
        if (it == subscribers.end() || !state.known) return;
        // Copies, because the call may end the subscription, and with the last one the state.
        const auto call = it->second.changed;
        const State now = state;
        call(now);
    }

    void TellAll() {
        std::vector<int> ids;
        for (const auto& [id, s] : subscribers) ids.push_back(id);
        for (int id : ids) Tell(id);
    }

    void Deliver(State fresh) {
        if (subscribers.empty()) return;  // the last one went while this was on its way
        state = std::move(fresh);
        TellAll();
    }
};

namespace {

// Reads what a session is playing and leaves the answer in the mailbox. It waits for the player without
// holding a thread, so one that has stopped answering costs nothing but the answer.
winrt::fire_and_forget ReadPiece(std::shared_ptr<Mailbox> box, Session session, uint64_t serial, bool covers) {
    Piece piece;
    try {
        if (const auto props = co_await session.TryGetMediaPropertiesAsync()) {
            piece.title = props.Title();
            piece.artist = props.Artist();
            piece.album = props.AlbumTitle();
            if (const auto picture = covers ? props.Thumbnail() : nullptr) {
                const auto stream = co_await picture.OpenReadAsync();
                const uint64_t size = stream ? stream.Size() : 0;
                if (size > 0 && size <= kMaxCover) {
                    const uint32_t want = static_cast<uint32_t>(size);
                    const auto read =
                        co_await stream.ReadAsync(streams::Buffer(want), want, streams::InputStreamOptions::None);
                    piece.cover = std::make_shared<Cover>(read.data(), read.data() + read.Length());
                }
            }
        }
    } catch (...) {
        // The player went away or refused in the middle: what was read until then is what there is.
    }
    box->Put([&](Mail& mail) { mail.pieces[serial] = std::move(piece); });
}

Playback FromStatus(Status status) {
    switch (status) {
    case Status::Playing: return Playback::Playing;
    case Status::Paused: return Playback::Paused;
    case Status::Opened:
    case Status::Changing: return Playback::Changing;
    default: return Playback::Stopped;
    }
}

template <typename Operation>
auto Await(const Operation& operation) {
    if (operation.wait_for(kPatience) == winrt::Windows::Foundation::AsyncStatus::Started) {
        operation.Cancel();
        winrt::throw_hresult(HRESULT_FROM_WIN32(ERROR_TIMEOUT));
    }
    return operation.GetResults();
}

// The worker thread's side: the only place that talks to the Windows Runtime.
class Worker {
public:
    Worker(std::shared_ptr<Mailbox> box, std::function<void(State)> publish,
           std::function<bool(const std::wstring&)> visible)
        : box_(std::move(box)), publish_(std::move(publish)), visible_(std::move(visible)) {}

    void Run() {
        for (;;) {
            Mail mail;
            {
                std::unique_lock<std::mutex> hold(box_->lock);
                const auto due = [&] { return box_->stop || box_->mail.Anything() || !box_->mail.watched; };
                if (holdBack_) box_->wake.wait_until(hold, firstStateBy_, due);
                else box_->wake.wait(hold, due);
                if (box_->stop || (!box_->mail.watched && box_->mail.requests.empty())) {
                    box_->mail = {};  // nobody is left to whom any of it matters
                    box_->running = false;
                    return;
                }
                mail.watched = box_->mail.watched;
                mail.covers = box_->mail.covers;
                std::swap(mail, box_->mail);
            }
            Handle(mail);
        }
    }

private:
    struct Tracked {
        uint64_t serial = 0;
        Session session{nullptr};
        Player player;
        bool asked = false;     // what it plays has been asked for
        bool answered = false;  // and it has told
        Session::MediaPropertiesChanged_revoker onPiece;
        Session::PlaybackInfoChanged_revoker onPlayback;
        Session::TimelinePropertiesChanged_revoker onTimeline;
    };

    void Handle(Mail& mail) {
        // The service behind this can be restarted, and then everything got from it is dead. So a failure is
        // answered by connecting afresh, once.
        for (int attempt = 0; attempt < 2; ++attempt) {
            try {
                Refresh(mail);
                break;
            } catch (...) {
                Log(L"media: the system's players cannot be read (0x%08X)", static_cast<unsigned>(winrt::to_hresult()));
                Disconnect();
            }
        }
        for (Request& request : mail.requests) {
            Outcome outcome = Execute(request);
            if (request.done)
                ui_thread::Post([done = std::move(request.done), outcome = std::move(outcome)] { done(outcome); });
        }
        if (mail.watched) Publish(mail.resend);
    }

    void Refresh(const Mail& mail) {
        bool reload = mail.listChanged;
        if (!manager_) {
            manager_ = Await(Manager::RequestAsync());
            const auto listChanged = [box = box_](auto&&, auto&&) { box->Put([](Mail& m) { m.listChanged = true; }); };
            onSessions_ = manager_.SessionsChanged(winrt::auto_revoke, listChanged);
            onCurrent_ = manager_.CurrentSessionChanged(winrt::auto_revoke, listChanged);
            firstStateBy_ = std::chrono::steady_clock::now() + kFirstState;
            reload = true;
        }
        if (reload) Reload();
        for (Tracked& t : tracked_) {
            if (const auto it = mail.pieces.find(t.serial); it != mail.pieces.end()) {
                t.answered = true;
                t.player.title = it->second.title;
                t.player.artist = it->second.artist;
                t.player.album = it->second.album;
                t.player.cover = it->second.cover;
            }
            const auto it = mail.news.find(t.serial);
            const unsigned news = it == mail.news.end() ? 0 : it->second;
            if (news & kPlayback) ReadPlayback(t);
            if (news & kTimeline) ReadTimeline(t);
            if (mail.watched && (!t.asked || (news & kPiece) || mail.coversWanted)) {
                t.asked = true;
                ReadPiece(box_, t.session, t.serial, mail.covers);
            }
        }
    }

    void Reload() {
        std::vector<Tracked> before = std::move(tracked_);
        tracked_.clear();
        system_ = -1;
        const Session current = manager_.GetCurrentSession();
        std::wstring currentId = current ? std::wstring(current.SourceAppUserModelId()) : std::wstring();
        for (const Session& session : manager_.GetSessions()) {
            PlayerRef ref{std::wstring(session.SourceAppUserModelId()), 0};
            if (visible_ && !visible_(ref.id)) continue;
            for (const Tracked& t : tracked_)
                if (t.player.ref.id == ref.id) ++ref.nth;
            Tracked t;
            t.serial = ++box_->lastSerial;
            t.session = session;
            // Carried over until it has answered again, so that a player does not go blank because another
            // one came or went.
            for (const Tracked& old : before) {
                if (old.player.ref != ref) continue;
                t.player = old.player;
                t.answered = old.answered;
            }
            t.player.ref = ref;
            t.player.name = NameOf(ref.id);
            const auto tell = [box = box_, serial = t.serial](unsigned what) {
                return [box, serial, what](auto&&, auto&&) { box->Put([=](Mail& m) { m.news[serial] |= what; }); };
            };
            t.onPiece = session.MediaPropertiesChanged(winrt::auto_revoke, tell(kPiece));
            t.onPlayback = session.PlaybackInfoChanged(winrt::auto_revoke, tell(kPlayback));
            t.onTimeline = session.TimelinePropertiesChanged(winrt::auto_revoke, tell(kTimeline));
            ReadPlayback(t);
            ReadTimeline(t);
            // The system hands out a new object each time, so the current one is recognised by its program
            // and, if that plays several things, by being the one that plays.
            if (!currentId.empty() && ref.id == currentId &&
                (system_ < 0 || (t.player.playback == Playback::Playing &&
                                 tracked_[system_].player.playback != Playback::Playing)))
                system_ = static_cast<int>(tracked_.size());
            tracked_.push_back(std::move(t));
        }
    }

    void ReadPlayback(Tracked& t) {
        Player& p = t.player;
        const auto info = t.session.GetPlaybackInfo();
        if (!info) return;
        p.playback = FromStatus(info.PlaybackStatus());
        const auto rate = info.PlaybackRate();
        p.rate = rate ? rate.Value() : 1.0;
        const auto can = info.Controls();
        if (!can) return;
        p.can.play = can.IsPlayEnabled();
        p.can.pause = can.IsPauseEnabled();
        p.can.toggle = can.IsPlayPauseToggleEnabled();
        p.can.next = can.IsNextEnabled();
        p.can.previous = can.IsPreviousEnabled();
        p.can.seek = can.IsPlaybackPositionEnabled();
    }

    void ReadTimeline(Tracked& t) {
        const auto line = t.session.GetTimelineProperties();
        if (!line) return;
        const auto ms = [](auto span) { return std::chrono::duration_cast<Milliseconds>(span); };
        const auto start = line.StartTime(), end = line.EndTime();
        t.player.position = ms(line.Position() - start);
        t.player.duration = std::max(ms(end - start), Milliseconds(0));
        const Clock::time_point asOf = winrt::clock::to_sys(line.LastUpdatedTime());
        t.player.asOf = asOf > Clock::time_point{} ? asOf : Clock::time_point{};
    }

    std::wstring NameOf(const std::wstring& id) {
        std::wstring& name = box_->names[id];
        if (name.empty()) name = AppName(id);
        return name;
    }

    Outcome Execute(const Request& request) {
        const State state = Snapshot();
        const Player* player = nullptr;
        if (request.named) {
            for (const Player& p : state.players)
                if (p.ref == request.player) player = &p;
        } else {
            player = Target(state, request.chosen);
        }
        const std::wstring& wanted = request.named ? request.player.id : request.chosen;
        if (!player) return {Outcome::Kind::NoPlayer, wanted.empty() ? std::wstring() : AppName(wanted)};

        Tracked& t = tracked_[player - state.players.data()];
        Outcome outcome{Outcome::Kind::Refused, player->name};
        try {
            ReadPlayback(t);  // a command before this one may have changed what it can do
            Command command = request.command;
            if (command == Command::PlayPause)
                command = PlayPauseFor(&t.player) == PlayPause::Pause ? Command::Pause : Command::Play;
            if (!Accepts(t.player, command)) {
                outcome.kind = Outcome::Kind::NotPossible;
                return outcome;
            }
            if (!MayCommandPlayer(t.player.ref.id)) return outcome;
            if (Await(Ask(t, command, request.position))) outcome.kind = Outcome::Kind::Done;
        } catch (...) {
            Log(L"media: %ls did not take a command (0x%08X)", player->name.c_str(),
                static_cast<unsigned>(winrt::to_hresult()));
        }
        return outcome;
    }

    winrt::Windows::Foundation::IAsyncOperation<bool> Ask(Tracked& t, Command command, Milliseconds position) {
        const Session& s = t.session;
        switch (command) {
        case Command::Pause: return t.player.can.pause ? s.TryPauseAsync() : s.TryTogglePlayPauseAsync();
        case Command::Next: return s.TrySkipNextAsync();
        case Command::Previous: return s.TrySkipPreviousAsync();
        case Command::Seek: {
            const auto line = s.GetTimelineProperties();
            const auto start = line ? line.StartTime() : winrt::Windows::Foundation::TimeSpan{};
            return s.TryChangePlaybackPositionAsync((start + winrt::Windows::Foundation::TimeSpan(position)).count());
        }
        default: return t.player.can.play ? s.TryPlayAsync() : s.TryTogglePlayPauseAsync();
        }
    }

    State Snapshot() const {
        State state;
        state.known = true;
        state.system = system_;
        for (const Tracked& t : tracked_) state.players.push_back(t.player);
        return state;
    }

    void Publish(bool resend) {
        const bool whole = std::all_of(tracked_.begin(), tracked_.end(), [](const Tracked& t) { return t.answered; });
        holdBack_ = !published_.known && !whole && std::chrono::steady_clock::now() < firstStateBy_;
        resend_ |= resend;
        if (holdBack_) return;
        State state = Snapshot();
        if (!resend_ && state == published_) return;
        resend_ = false;
        published_ = state;
        publish_(std::move(state));
    }

    void Disconnect() {
        tracked_.clear();
        system_ = -1;
        onSessions_ = {};
        onCurrent_ = {};
        manager_ = nullptr;
    }

    const std::shared_ptr<Mailbox> box_;
    const std::function<void(State)> publish_;
    const std::function<bool(const std::wstring&)> visible_;

    Manager manager_{nullptr};
    Manager::SessionsChanged_revoker onSessions_;
    Manager::CurrentSessionChanged_revoker onCurrent_;
    std::vector<Tracked> tracked_;
    int system_ = -1;

    State published_;
    bool resend_ = false;
    bool holdBack_ = false;  // the first state is not whole yet and may still be waited for
    std::chrono::steady_clock::time_point firstStateBy_;
};

struct ThreadStart {
    std::shared_ptr<Mailbox> box;
    std::function<void(State)> publish;
    std::function<bool(const std::wstring&)> visible;
};

unsigned __stdcall ThreadMain(void* param) {
    const std::unique_ptr<ThreadStart> start(static_cast<ThreadStart*>(param));
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    Worker(start->box, start->publish, start->visible).Run();
    winrt::clear_factory_cache();  // or the classes would stay loaded for a next time that may never come
    winrt::uninit_apartment();
    return 0;
}

}  // namespace

void Players::Hub::Start() {
    auto start = std::make_unique<ThreadStart>();
    start->box = box;
    start->visible = visible;
    start->publish = [weak = weak_from_this()](State state) {
        ui_thread::Post([weak, state = std::move(state)]() mutable {
            if (const auto hub = weak.lock()) hub->Deliver(std::move(state));
        });
    };
    const HANDLE started = reinterpret_cast<HANDLE>(_beginthreadex(nullptr, 0, ThreadMain, start.get(), 0, nullptr));
    if (!started) {
        Log(L"media: no thread to read the players with");
        std::lock_guard<std::mutex> hold(box->lock);
        box->running = false;  // the next call tries again
        return;
    }
    (void)start.release();
    if (thread) CloseHandle(thread);
    thread = started;
}

Players::Players(std::function<bool(const std::wstring& id)> visible) : hub_(std::make_shared<Hub>()) {
    hub_->visible = std::move(visible);
}

Players::~Players() {
    hub_->subscribers.clear();
    {
        std::lock_guard<std::mutex> hold(hub_->box->lock);
        hub_->box->stop = true;
    }
    hub_->box->wake.notify_one();
    // So that it lets go of the Windows Runtime before the process ends. If it is stuck on a player that
    // does not answer, the process ends without that.
    if (hub_->thread) WaitForSingleObject(hub_->thread, 1000);
}

Players::Subscription Players::Subscribe(Detail detail, std::function<void(const State&)> changed) {
    Subscription s;
    s.hub_ = hub_;
    s.id_ = ++hub_->lastId;
    hub_->subscribers[s.id_] = {detail, std::move(changed)};
    if (hub_->state.known) {
        ui_thread::Post([weak = s.hub_, id = s.id_] {
            if (const auto hub = weak.lock()) hub->Tell(id);
        });
        hub_->Put([](Mail&) {});
    } else {
        hub_->Put([](Mail& mail) { mail.resend = true; });
    }
    return s;
}

void Players::Subscription::Reset() {
    const int id = std::exchange(id_, 0);
    const auto hub = hub_.lock();
    hub_.reset();
    if (!hub || !hub->subscribers.erase(id)) return;
    if (hub->subscribers.empty()) hub->state = {};
    hub->Put([](Mail&) {});
}

const State& Players::Now() const {
    return hub_->state;
}

void Players::Choose(std::wstring id) {
    if (id == hub_->chosen) return;
    hub_->chosen = std::move(id);
    ui_thread::Post([weak = std::weak_ptr<Hub>(hub_)] {
        if (const auto hub = weak.lock()) hub->TellAll();
    });
}

const std::wstring& Players::Chosen() const {
    return hub_->chosen;
}

void Players::Send(Command command, Done done, Milliseconds position) {
    Request request;
    request.command = command;
    request.position = position;
    request.chosen = hub_->chosen;
    request.done = std::move(done);
    hub_->Put([&](Mail& mail) { mail.requests.push_back(std::move(request)); });
}

void Players::SendTo(const PlayerRef& player, Command command, Done done, Milliseconds position) {
    Request request;
    request.command = command;
    request.position = position;
    request.named = true;
    request.player = player;
    request.done = std::move(done);
    hub_->Put([&](Mail& mail) { mail.requests.push_back(std::move(request)); });
}

}  // namespace mixbar::media
