// Who was heard, and when, with made-up meters that behave as those of Windows do: they show the loudest
// sample of the last 100 ms, go on doing so after the stream was stopped, and are gone with the program.
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

#include "audio/activity.h"
#include "check.h"
#include "fake_sessions.h"

using namespace mixbar::audio;

namespace {

constexpr double kNever = std::numeric_limits<double>::infinity();

float Db(double db) { return static_cast<float>(std::pow(10.0, db / 20)); }
bool Near(double a, double b, double within) { return std::abs(a - b) <= within; }

std::shared_ptr<const Source> Who(const std::wstring& name) {
    return std::make_shared<Source>(Source{L"c:\\" + name + L".exe", name, L"C:\\" + name + L".exe", false});
}

struct Played {
    double from, to;
    float level;
};

// A session, and what its program plays.
struct Meter {
    std::shared_ptr<const Source> source;
    std::vector<Played> plays;
    double exits = kNever;  // and from then on there is no meter
    double stops = kNever;  // the stream, while the program stays
    float volume = 1;
    double mutedFrom = kNever, mutedTo = kNever;
    uint32_t number = 0;
    MeterFollower follower;

    float Peak(double t) const {
        float peak = 0;
        if (t >= exits) return 0;
        for (const Played& p : plays)
            if (p.from <= t && std::min(p.to, stops) > t - kMeterHoldMs) peak = std::max(peak, p.level);
        return peak;
    }
};

struct Bench {
    explicit Bench(double phase = 0, ActivityRules rules = {}) : record(0, rules), next(phase) {}

    Meter& Add(const std::wstring& name, std::vector<Played> plays) {
        Meter m;
        m.source = Who(name);
        m.plays = std::move(plays);
        m.number = static_cast<uint32_t>(meters.size() + 1);
        meters.push_back(m);
        return meters.back();
    }
    // Reads the meters as the sessions' thread does: every 31 ms, and at once when a stream stops.
    void Run(double until) {
        while (next <= until) {
            double t = next;
            for (const Meter& m : meters)
                for (double event : {m.exits, m.stops})
                    if (event > last && event < t) t = event;
            if (t == next) next += 31.25;
            last = t;
            for (Meter& m : meters) Read(m, t);
            if (levels.empty() || t - levels.front().levels.front().at < 100) continue;
            record.Add(levels);
            levels.clear();
        }
        record.Add(levels);
        levels.clear();
    }
    void Read(Meter& m, double t) {
        const bool muted = t >= m.mutedFrom && t < m.mutedTo;
        std::vector<Level> found;
        m.follower.Read(t, muted ? 0 : m.Peak(t) * m.volume, !muted && t < m.exits && t < m.stops, found);
        if (found.empty()) return;
        auto track = std::find_if(levels.begin(), levels.end(), [&](const Track& k) { return k.session == m.number; });
        if (track == levels.end()) track = levels.insert(track, Track{m.number, m.source, {}});
        track->levels.insert(track->levels.end(), found.begin(), found.end());
    }
    // Empty if it is not there.
    ProgramActivity Look(const std::wstring& name) { return Find(record.Look(last), name); }
    static ProgramActivity Find(const ActivitySnapshot& s, const std::wstring& name) {
        for (const ProgramActivity& p : s.programs)
            if (p.source->name == name) return p;
        return {};
    }
    std::wstring Ranking() {
        const ActivitySnapshot s = record.Look(last);
        std::wstring out;
        for (size_t i : s.loudest) out += s.programs[i].source->name + L" ";
        return out;
    }

    std::vector<Meter> meters;  // a reference from Add is good until the next Add
    ActivityRecord record;
    Levels levels;
    double next, last = -1;
};

std::vector<Played> Pulses(double from, double until, double on, double off, float level) {
    std::vector<Played> out;
    for (double t = from; t < until; t += on + off) out.push_back({t, t + on, level});
    return out;
}

}  // namespace

// ---------------------------------------------------------------- when

TEST(ActivitySoundsAreWhereTheyWerePlayed) {
    for (double phase = 0; phase < 32; phase += 3)
        for (double length : {50.0, 80.0, 400.0, 3000.0}) {
            Bench b(phase);
            b.Add(L"chat", {{1000, 1000 + length, Db(-60)}});
            b.Run(6000);
            const ProgramActivity a = b.Look(L"chat");
            CHECK(a.sounds.size() == 1);
            if (a.sounds.size() != 1) continue;
            CHECK(Near(a.sounds[0].from, 1000, 50) && Near(a.sounds[0].to, 1000 + length, 50));
            CHECK(Near(a.sounds[0].loudest, Db(-60), 1e-5) && !a.sounds[0].going);
        }
}

TEST(ActivityCatchesAProgramThatPlays50MsAndExits) {
    for (double phase = 0; phase < 32; phase += 1) {
        Bench b(phase);
        b.Add(L"ding", {{1000, 1050, Db(-50)}}).exits = 1050;
        b.Run(1500);
        const ProgramActivity a = b.Look(L"ding");
        CHECK(a.sounds.size() == 1 && Near(a.sounds[0].from, 1000, 50) && Near(a.sounds[0].to, 1050, 50));
    }
}

TEST(ActivityCatchesASingleSampleOfAProgramThatStays) {
    for (double phase = 0; phase < 32; phase += 1) {
        Bench b(phase);
        b.Add(L"tick", {{1000, 1000.02, Db(-40)}});
        b.Run(1500);
        const ProgramActivity a = b.Look(L"tick");
        CHECK(a.sounds.size() == 1 && Near(a.sounds[0].from, 1000, 50) && a.sounds[0].to > a.sounds[0].from);
    }
}

TEST(ActivityKeepsASoundWhoseStreamWasStopped) {
    Bench b;
    b.Add(L"player", {{1000, 9000, Db(-30)}}).stops = 2000;
    b.Run(4000);
    const ProgramActivity a = b.Look(L"player");
    // The meter stays up for a while after that, which is not another sound.
    CHECK(a.sounds.size() == 1 && Near(a.sounds[0].to, 2000, 5) && !a.sounds[0].going);
}

TEST(MeterFollowerTellsOfAStreamThatCameAndWentBetweenReadings) {
    MeterFollower f;
    std::vector<Level> out;
    f.Read(1000, 0.5f, false, out);
    CHECK(out.size() == 2 && out[0].heard == 0.5f && out[1].heard == 0 && out[1].cut);
    f.Read(1040, 0.5f, false, out);  // the same sound, still in the meter
    CHECK(out.size() == 2 && !f.Audible());
    f.Read(1300, 0.5f, false, out);  // another one
    CHECK(out.size() == 4);
}

TEST(ActivityJoinsShortPauses) {
    Bench b;
    b.Add(L"short", Pulses(1000, 3000, 100, 350, Db(-30)));
    b.Add(L"long", Pulses(1000, 3000, 100, 900, Db(-30)));
    b.Run(5000);
    const ProgramActivity a = b.Look(L"short"), c = b.Look(L"long");
    CHECK(a.sounds.size() == 1 && Near(a.sounds[0].from, 1000, 50) && Near(a.sounds[0].to, 2900, 50));
    CHECK(c.sounds.size() == 2 && Near(c.sounds[0].to, 1100, 50) && Near(c.sounds[1].from, 2000, 50));
}

TEST(ActivityASoundThatGoesOnSaysSo) {
    Bench b;
    b.Add(L"music", {{1000, 9000, Db(-20)}});
    b.Run(5000);
    const ProgramActivity a = b.Look(L"music");
    CHECK(a.sounds.size() == 1 && a.sounds[0].going && Near(a.sounds[0].to, 5000, 32));
}

TEST(ActivityTheMinuteSlides) {
    Bench b;
    b.Add(L"early", {{1000, 2000, Db(-30)}});
    b.Add(L"across", {{1000, 10000, Db(-30)}});
    b.Run(61500);
    CHECK(b.Look(L"early").sounds.size() == 1);
    b.Run(62500);
    CHECK(b.Look(L"early").sounds.empty());
    const ProgramActivity a = b.Look(L"across");  // not cut off where the minute begins
    CHECK(a.sounds.size() == 1 && Near(a.sounds[0].from, 1000, 50));
    b.Run(70500);
    CHECK(b.record.Look(70500).programs.empty());
}

TEST(ActivitySleepingIsNotSounding) {
    const auto who = Who(L"music");
    ActivityRecord r(0);
    r.Add({{1, who, {{1000, 0.5f, false}, {1030, 0.5f, false}}}});
    r.Add({{1, who, {{31000, 0.5f, false}, {31030, 0.5f, false}}}});  // and it goes on when the computer wakes
    const ProgramActivity a = Bench::Find(r.Look(31040), L"music");
    CHECK(a.sounds.size() == 2 && a.sounds[0].to < 1100 && !a.sounds[0].going && a.sounds[1].going);
    CHECK(Near(a.since, 31000, 1) && !a.steady);
}

// ---------------------------------------------------------------- what counts

TEST(ActivityIgnoresNoiseAndStreamsThatPlayNothing) {
    Bench b;
    b.Add(L"silent", {{0, 5000, 0}});
    b.Add(L"dither", {{0, 5000, Db(-84)}});
    b.Add(L"soft", {{0, 5000, Db(-69)}});
    b.Run(4000);
    CHECK(b.Look(L"silent").sounds.empty() && b.Look(L"dither").sounds.empty());
    CHECK(b.Look(L"soft").sounds.size() == 1);
    CHECK(b.Ranking() == L"soft ");
}

TEST(ActivityGoesByWhatIsHeard) {
    Bench b;
    b.Add(L"muted", {{0, 5000, 1}}).mutedFrom = 0;
    b.Add(L"down", {{0, 5000, Db(-40)}}).volume = 0.01f;  // -80 dB
    b.Add(L"half", {{0, 5000, 0.5f}}).volume = 0.5f;
    b.Run(4000);
    CHECK(b.Look(L"muted").sounds.empty() && b.Look(L"down").sounds.empty());
    CHECK(Near(b.Look(L"half").sounds[0].loudest, 0.25, 1e-6));
}

TEST(ActivityMutingEndsASound) {
    Bench b;
    Meter& m = b.Add(L"game", {{0, 9000, 0.5f}});
    m.mutedFrom = 2000;
    m.mutedTo = 4000;
    b.Run(6000);
    const ProgramActivity a = b.Look(L"game");
    CHECK(a.sounds.size() == 2 && Near(a.sounds[0].to, 2000, 50) && Near(a.sounds[1].from, 4000, 50) && a.sounds[1].going);
}

// ---------------------------------------------------------------- who

TEST(ActivityAProgramThatExitedStaysAndIsTheSameWhenItReturns) {
    Bench b;
    b.Add(L"mail", {{1000, 1200, Db(-30)}}).exits = 1250;
    b.Run(5000);
    const ProgramActivity gone = b.Look(L"mail");
    CHECK(gone.sounds.size() == 1 && gone.source->path == L"C:\\mail.exe");
    b.Add(L"mail", {{20000, 20200, Db(-40)}}).exits = 20250;  // another process: another session
    b.Run(25000);
    const ActivitySnapshot s = b.record.Look(25000);
    CHECK(s.programs.size() == 1 && s.programs[0].sounds.size() == 2);
    CHECK(s.programs[0].source->program == gone.source->program);
}

TEST(ActivitySessionsOfOneProgramAreOneProgram) {
    Bench b;
    b.Add(L"browser", {{1000, 3000, Db(-30)}});
    b.Add(L"browser", {{2000, 5000, Db(-20)}});
    b.Run(4000);
    ProgramActivity a = b.Look(L"browser");
    CHECK(a.sounds.size() == 1 && a.sounds[0].going && Near(a.sounds[0].from, 1000, 50));
    b.Run(7000);
    a = b.Look(L"browser");
    CHECK(a.sounds.size() == 1 && Near(a.sounds[0].to, 5000, 50) && Near(a.sounds[0].loudest, Db(-20), 1e-5));
}

TEST(ActivityTheLastToBeginIsFirst) {
    Bench b;
    b.Add(L"music", {{0, 60000, Db(-10)}});
    b.Add(L"ding", {{5000, 5100, Db(-40)}});
    b.Add(L"dong", {{8000, 8100, Db(-40)}});
    b.Run(10000);
    const ActivitySnapshot s = b.record.Look(10000);
    CHECK(s.programs.size() == 3 && s.programs[0].source->name == L"dong" && s.programs[1].source->name == L"ding");
}

TEST(ActivityASessionThatTurnsOutToBeAnothersMovesOver) {
    ActivityRecord r(0);
    r.Add({{1, Who(L"helper"), {{100, 0.5f, false}, {130, 0.5f, false}}}});
    r.Add({{1, Who(L"app"), {{160, 0.5f, false}, {190, 0, true}}}});
    const ActivitySnapshot s = r.Look(200);
    CHECK(Bench::Find(s, L"helper").sounds.size() == 1 && !Bench::Find(s, L"helper").sounds[0].going);
    CHECK(Bench::Find(s, L"app").sounds.size() == 1);
}

// ---------------------------------------------------------------- how loud, how long

TEST(ActivityTheLoudestIsFirst) {
    Bench b;
    b.Add(L"soft", {{0, 60000, Db(-40)}});
    b.Add(L"loud", {{0, 60000, Db(-20)}});
    b.Add(L"turned down", {{0, 60000, Db(-10)}}).volume = 0.1f;  // -30 dB
    b.Run(3000);
    CHECK(b.Ranking() == L"loud turned down soft ");
    b.Add(L"new", {{3000, 60000, Db(-5)}});
    b.Run(3300);
    CHECK(b.Ranking() == L"new loud turned down soft ");
}

TEST(ActivityTheOrderDoesNotFlicker) {
    // Two programs as loud as each other, whose peaks jump about by 12 dB, as music does.
    Bench b;
    unsigned seed = 1;
    const auto random = [&] { return ((seed = seed * 1103515245 + 12345) >> 16 & 1023) / 1023.0; };
    for (const wchar_t* name : {L"one", L"two"}) {
        std::vector<Played> plays;
        for (double t = 0; t < 60000; t += 100) plays.push_back({t, t + 100, Db(-30 + 12 * random())});
        b.Add(name, plays);
    }
    int changes = 0;
    std::wstring order;
    for (double t = 1000; t < 60000; t += 100) {
        b.Run(t);
        const std::wstring now = b.Ranking();
        changes += !order.empty() && now != order;
        order = now;
    }
    CHECK(changes <= 2);
}

TEST(ActivityTheOrderFollowsARealChange) {
    Bench b;
    b.Add(L"fades", {{0, 10000, Db(-20)}, {10000, 60000, Db(-50)}});
    b.Add(L"stays", {{0, 60000, Db(-30)}});
    b.Run(9000);
    CHECK(b.Ranking() == L"fades stays ");
    b.Run(13000);
    CHECK(b.Ranking() == L"stays fades ");
}

TEST(ActivitySteadyIsWithoutALongPause) {
    Bench b;
    b.Add(L"hum", {{1000, 90000, Db(-50)}});
    b.Add(L"alarm", Pulses(1000, 90000, 100, 900, Db(-30)));  // a beep every second does not let up either
    b.Add(L"chat", Pulses(1000, 90000, 300, 4700, Db(-30)));
    b.Run(9000);
    CHECK(b.Look(L"hum").sounding && !b.Look(L"hum").steady);
    b.Run(81100);
    const ProgramActivity hum = b.Look(L"hum"), alarm = b.Look(L"alarm"), chat = b.Look(L"chat");
    // Since when, though that was more than a minute ago.
    CHECK(hum.steady && Near(hum.since, 1000, 50));
    CHECK(alarm.steady && Near(alarm.since, 1000, 50) && alarm.sounds.size() > 50);
    CHECK(chat.sounding && !chat.steady && Near(chat.since, 81000, 50));
}

TEST(ActivityAfterAPauseAProgramIsNoLongerSounding) {
    Bench b;
    b.Add(L"video", {{0, 12000, Db(-30)}, {13500, 20000, Db(-30)}});
    b.Run(13000);
    CHECK(b.Look(L"video").steady);  // in the pause
    b.Run(19000);
    CHECK(Near(b.Look(L"video").since, 0, 50));
    b.Run(21500);
    CHECK(b.Look(L"video").sounding);
    b.Run(22500);
    const ProgramActivity a = b.Look(L"video");
    CHECK(!a.sounding && !a.steady && a.loudness == 0 && a.sounds.size() == 2);
    CHECK(b.Ranking().empty());
}

// ---------------------------------------------------------------- the recorder

TEST(ActivityRecordsWhileSomebodyWantsIt) {
    const auto sessions = std::make_shared<FakeSessions>();
    Activity activity(sessions);
    CHECK(!activity.Recording() && sessions->LevelSubscribers() == 0 && activity.Look().programs.empty());
    int first = 0, second = 0;
    auto one = activity.Record([&] { ++first; });
    auto two = activity.Record([&] { ++second; });
    CHECK(activity.Recording() && sessions->LevelSubscribers() == 1);
    const double now = MeterClock();
    sessions->Hear({{1, Who(L"music"), {{now, 0.5f, false}}}});
    CHECK(first == 1 && second == 1 && activity.Look().programs.size() == 1 && activity.Look().loudest.size() == 1);
    one.reset();
    sessions->Hear({{1, Who(L"music"), {{now + 30, 0.5f, false}}}});
    CHECK(first == 1 && second == 2 && activity.Look().programs.size() == 1);
    two.reset();
    CHECK(!activity.Recording() && sessions->LevelSubscribers() == 0 && activity.Look().programs.empty());
    one = activity.Record();  // and begins with nothing
    CHECK(activity.Recording() && activity.Look().programs.empty());
}

TEST(ActivityUsersMayLeaveWhenTheyAreTold) {
    const auto sessions = std::make_shared<FakeSessions>();
    auto activity = std::make_unique<Activity>(sessions);
    std::unique_ptr<Subscription> one, two;
    int told = 0;
    one = activity->Record([&] {
        ++told;
        two.reset();
        one.reset();
    });
    two = activity->Record([&] { ++told; });
    sessions->Hear({{1, Who(L"music"), {{MeterClock(), 0.5f, false}}}});
    CHECK(told == 1 && !activity->Recording() && sessions->LevelSubscribers() == 0);
    one = activity->Record();
    activity.reset();  // before its user
    one.reset();
    CHECK(sessions->LevelSubscribers() == 0);
}
