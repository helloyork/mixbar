// A made-up audio system for testing what decides over everybody's sound.
//
// It has the property of Windows that makes Solo hard: a mute is remembered by device and executable,
// and the next process of that program starts with it. Nothing happens by itself: requests wait until
// Pump, as they wait for the sessions' thread in the real one, so tests decide what overlaps.
#pragma once

#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include "audio/sessions.h"
#include "features/feature.h"

class FakeSessions : public mixbar::audio::Sessions {
public:
    using Session = mixbar::audio::Session;
    using Listing = mixbar::audio::Listing;
    using Change = mixbar::audio::Change;

    // ---- the world, as tests set it up

    // A process starts to play. Its session has the mute Windows remembers.
    Session& Play(const std::wstring& path, DWORD pid, const std::wstring& device = L"speakers") {
        Session s;
        s.device = device;
        s.identifier = device + L"|" + path;
        s.instance = s.identifier + L"|" + std::to_wstring(pid);
        s.pid = s.owner = pid;
        s.path = s.ownerPath = s.program = path;
        s.name = path.substr(path.find_last_of(L'\\') + 1);
        s.active = true;
        s.muted = remembered[s.identifier];
        world.push_back(s);
        return world.back();
    }
    Session& PlaySystemSounds(const std::wstring& device = L"speakers") {
        Session& s = Play(L"#system", 0, device);
        s.path = s.ownerPath = L"";
        s.system = true;
        s.program = L"system";
        return s;
    }
    void Quit(DWORD pid) {
        world.erase(std::remove_if(world.begin(), world.end(), [&](const Session& s) { return s.pid == pid; }), world.end());
        const auto it = ends.find(pid);
        if (it == ends.end() || !it->second) return;
        const std::function<void()> ended = *it->second;
        ended();
    }
    // In the volume mixer, say.
    void MuteByHand(DWORD pid, bool muted) {
        for (Session& s : world)
            if (s.pid == pid) Set(s, muted);
    }
    bool Muted(DWORD pid) const {
        for (const Session& s : world)
            if (s.pid == pid) return s.muted;
        return false;
    }

    std::vector<Session> world;
    std::map<std::wstring, bool> remembered;  // by identifier
    mixbar::audio::Target front;              // the program behind whatever window is asked about,
    std::map<HWND, mixbar::audio::Target> fronts;  // unless the window is here
    std::function<void(const std::vector<Change>&)> beforeApply;
    int reads = 0, applies = 0;
    size_t Subscribers() const { return subscribers_.size(); }

    // ---- time

    // Carries out what was asked for, in order, until nothing more is asked. Subscribers then hear of it.
    void Pump() {
        for (bool again = true; again;) {
            again = !jobs_.empty();
            std::vector<Job> jobs;
            jobs.swap(jobs_);
            for (Job& j : jobs) {
                if (j.ticket) Carry(j);
                Listing l = List();
                if (const auto it = fronts.find(j.window); it != fronts.end()) l.front = it->second;
                if (j.done) j.done(l);
            }
            Tell();
            again |= !jobs_.empty();
        }
    }
    Listing List() const {
        Listing l;
        l.sessions = world;
        l.programs = mixbar::audio::GroupByProgram(world);
        l.front = front;
        l.applied = applied_;
        return l;
    }
    // Delivers a list, perhaps one that was read some time ago.
    void Tell(const Listing& l) {
        const auto all = subscribers_;
        for (const auto& s : all)
            if (*s) (*s)(l);
    }
    void Tell() { Tell(List()); }

    // ---- Sessions

    void Read(HWND window, Handler done) override {
        ++reads;
        jobs_.push_back({{}, 0, std::move(done), window});
    }
    uint64_t Apply(std::vector<Change> changes, Handler done) override {
        jobs_.push_back({std::move(changes), ++tickets_, std::move(done)});
        return tickets_;
    }
    std::optional<Listing> ApplyAndWait(std::vector<Change> changes, DWORD) override {
        std::vector<Job> jobs;
        jobs.swap(jobs_);
        for (Job& j : jobs)
            if (j.ticket) Carry(j);
        Job now{std::move(changes), ++tickets_, {}};
        if (dead) return std::nullopt;
        Carry(now);
        return List();
    }
    std::unique_ptr<mixbar::audio::Subscription> Subscribe(Handler changed) override {
        subscribers_.push_back(std::make_shared<Handler>(std::move(changed)));
        return std::make_unique<Watch>(*this, subscribers_.back());
    }
    std::unique_ptr<mixbar::audio::Subscription> SubscribeLevels(std::function<void(const mixbar::audio::Levels&)> heard) override {
        levelSubscribers_.push_back(std::make_shared<LevelHandler>(std::move(heard)));
        return std::make_unique<LevelWatch>(*this, levelSubscribers_.back());
    }
    // The meters have shown this.
    void Hear(const mixbar::audio::Levels& levels) {
        const auto all = levelSubscribers_;
        for (const auto& s : all) (*s)(levels);
    }
    size_t LevelSubscribers() const { return levelSubscribers_.size(); }
    std::unique_ptr<mixbar::audio::Subscription> WhenProcessEnds(DWORD pid, std::function<void()> ended) override {
        ends[pid] = std::make_shared<std::function<void()>>(std::move(ended));
        return std::make_unique<End>(*this, pid);
    }

    bool dead = false;  // the audio service does not answer
    std::map<DWORD, std::shared_ptr<std::function<void()>>> ends;

private:
    struct Job {
        std::vector<Change> changes;
        uint64_t ticket;
        Handler done;
        HWND window = nullptr;
    };
    struct Watch : mixbar::audio::Subscription {
        Watch(FakeSessions& f, std::shared_ptr<Handler> h) : fake(f), handler(std::move(h)) {}
        ~Watch() override {
            auto& all = fake.subscribers_;
            all.erase(std::remove(all.begin(), all.end(), handler), all.end());
        }
        FakeSessions& fake;
        std::shared_ptr<Handler> handler;
    };
    using LevelHandler = std::function<void(const mixbar::audio::Levels&)>;
    struct LevelWatch : mixbar::audio::Subscription {
        LevelWatch(FakeSessions& f, std::shared_ptr<LevelHandler> h) : fake(f), handler(std::move(h)) {}
        ~LevelWatch() override {
            auto& all = fake.levelSubscribers_;
            all.erase(std::remove(all.begin(), all.end(), handler), all.end());
        }
        FakeSessions& fake;
        std::shared_ptr<LevelHandler> handler;
    };
    struct End : mixbar::audio::Subscription {
        End(FakeSessions& f, DWORD p) : fake(f), pid(p) {}
        ~End() override { fake.ends.erase(pid); }
        FakeSessions& fake;
        DWORD pid;
    };

    void Set(Session& s, bool muted) {
        s.muted = muted;
        remembered[s.identifier] = muted;
    }
    void Carry(const Job& j) {
        if (!j.changes.empty()) ++applies;
        if (beforeApply && !j.changes.empty()) beforeApply(j.changes);
        for (const Change& c : j.changes)
            for (Session& s : world) {
                if (s.instance != c.instance) continue;
                if (c.muted) Set(s, *c.muted);
                if (c.volume) s.volume = *c.volume;
            }
        applied_ = j.ticket;
    }

    std::vector<Job> jobs_;
    std::vector<std::shared_ptr<Handler>> subscribers_;
    std::vector<std::shared_ptr<LevelHandler>> levelSubscribers_;
    uint64_t tickets_ = 0, applied_ = 0;
};

class FakeNotices : public mixbar::ui::Notices {
public:
    void Show(const mixbar::ui::Notice& n) override { shown.push_back(n); }
    std::vector<mixbar::ui::Notice> shown;
};

class FakeShell : public mixbar::Shell {
public:
    void ToggleOverlay() override {}
    void ShowPanel(const std::wstring&) override {}
    void ToggleWidgets() override {}
    bool WidgetsShown() const override { return true; }
};
