#include "audio/activity.h"

#include <algorithm>
#include <cmath>

namespace mixbar::audio {

namespace {

// A sound of one reading has no length that could be measured, and something has to be drawn.
constexpr double kShortestMs = 10;

// Levels come every 30 ms. If one session's are this far apart, nothing was read in between (the computer
// slept), and what was heard before and after are two sounds.
constexpr double kLostMs = 1000;

}  // namespace

// ---------------------------------------------------------------- the record

void ActivityRecord::Add(const Levels& levels) {
    double until = advanced_;
    for (const Track& t : levels) {
        auto voice = voices_.find(t.session);
        // It can turn out later whose session it is (its program opens a window).
        if (voice != voices_.end() && voice->second.program->source->program != t.source->program) {
            End(voice->second, voice->second.last);
            voices_.erase(voice);
            voice = voices_.end();
        }
        for (const Level& l : t.levels) {
            until = std::max(until, l.at);
            if (voice != voices_.end() && l.at - voice->second.last > kLostMs) {
                End(voice->second, voice->second.last);
                voices_.erase(voice);
                voice = voices_.end();
            }
            if (l.heard >= kAudible) {
                Program& p = programs_[t.source->program];
                p.source = t.source;
                if (voice == voices_.end()) voice = voices_.emplace(t.session, Voice{&p, l.at, l.at, 0, 0}).first;
                Voice& v = voice->second;
                v.last = l.at;
                v.heard = l.heard;
                v.loudest = std::max(v.loudest, l.heard);
                Hear(p, l);
            } else if (voice != voices_.end()) {
                End(voice->second, l.cut ? l.at : l.at - kMeterHoldMs);
                voices_.erase(voice);
                voice = voices_.end();
            }
        }
    }
    Advance(until);
}

// Keeps the stretch a program has been sounding in.
void ActivityRecord::Hear(Program& p, const Level& level) {
    if (!p.sounded || level.at - p.last > rules_.pause) {
        p.sounded = true;
        p.since = p.last = level.at;
        p.power = 0;
    }
    // Sessions of one program are told one after the other, so this one may have begun earlier.
    p.since = std::min(p.since, level.at);
    p.last = std::max(p.last, level.at);
    p.heard = std::max(p.heard, level.heard);
}

void ActivityRecord::End(const Voice& v, double at) {
    Join(v.program->sounds, {v.from, std::max(at, v.from + kShortestMs), v.loudest, false});
}

// Adds a sound where it belongs, as one with those it overlaps or nearly touches.
void ActivityRecord::Join(std::vector<Sound>& sounds, Sound s) const {
    auto at = sounds.end();
    while (at != sounds.begin()) {
        const Sound& before = *(at - 1);
        if (before.from > s.to + rules_.join) {
            --at;
            continue;
        }
        if (before.to < s.from - rules_.join) break;
        s.from = std::min(s.from, before.from);
        s.to = std::max(s.to, before.to);
        s.loudest = std::max(s.loudest, before.loudest);
        s.going |= before.going;
        at = sounds.erase(at - 1);
    }
    sounds.insert(at, s);
}

// Brings loudness and order up to a later time, and forgets what is too long ago.
void ActivityRecord::Advance(double now) {
    if (now <= advanced_) return;
    const double weight = 1 - std::exp(-(now - advanced_) / rules_.smooth);
    advanced_ = now;
    for (const auto& [session, v] : voices_) v.program->heard = std::max(v.program->heard, v.heard);
    for (auto& [key, p] : programs_) {
        // One that has just begun is as loud as it is, and does not have to work its way up.
        const double power = static_cast<double>(p.heard) * p.heard;
        p.power = p.power == 0 ? power : p.power + weight * (power - p.power);
        p.heard = 0;
    }

    const auto voiced = [&](const Program& p) {
        return std::any_of(voices_.begin(), voices_.end(), [&](const auto& v) { return v.second.program == &p; });
    };
    for (auto& [key, p] : programs_) {
        if (p.sounded && now - p.last > rules_.pause && !voiced(p)) {
            p.sounded = false;
            p.power = 0;
        }
        const auto at = std::find(loudest_.begin(), loudest_.end(), &p);
        if (!p.sounded && at != loudest_.end()) loudest_.erase(at);
        if (p.sounded && at == loudest_.end())
            loudest_.insert(std::find_if(loudest_.begin(), loudest_.end(), [&](const Program* o) { return o->power < p.power; }), &p);
    }
    // Two that are about as loud would change places all the time if the louder one were always first.
    const double margin = static_cast<double>(rules_.overtake) * rules_.overtake;
    for (bool again = true; again;) {
        again = false;
        for (size_t i = 1; i < loudest_.size(); ++i) {
            if (loudest_[i]->power <= loudest_[i - 1]->power * margin) continue;
            std::swap(loudest_[i], loudest_[i - 1]);
            again = true;
        }
    }

    for (auto it = programs_.begin(); it != programs_.end();) {
        Program& p = it->second;
        p.sounds.erase(std::remove_if(p.sounds.begin(), p.sounds.end(), [&](const Sound& s) { return s.to < now - rules_.window; }),
                       p.sounds.end());
        if (p.sounds.empty() && !p.sounded) it = programs_.erase(it);
        else ++it;
    }
}

ActivitySnapshot ActivityRecord::Look(double now) {
    Advance(now);
    ActivitySnapshot out;
    out.now = now;
    out.recordingSince = began_;
    std::vector<const Program*> who;
    for (const auto& [key, p] : programs_) {
        ProgramActivity a;
        a.source = p.source;
        a.sounds = p.sounds;
        for (const auto& [session, v] : voices_)
            if (v.program == &p) Join(a.sounds, {v.from, std::max(v.last, v.from + kShortestMs), v.loudest, true});
        a.sounding = p.sounded;
        if (p.sounded) {
            a.loudness = static_cast<float>(std::sqrt(p.power));
            a.since = p.since;
            a.steady = p.last - p.since >= rules_.steady;
        }
        if (a.sounds.empty()) continue;
        // In order, with the keys' own order for those that began together.
        const auto at = std::find_if(out.programs.begin(), out.programs.end(),
                                     [&](const ProgramActivity& o) { return o.sounds.back().from < a.sounds.back().from; });
        who.insert(who.begin() + (at - out.programs.begin()), &p);
        out.programs.insert(at, std::move(a));
    }
    for (const Program* p : loudest_)
        if (const auto at = std::find(who.begin(), who.end(), p); at != who.end()) out.loudest.push_back(at - who.begin());
    return out;
}

// ---------------------------------------------------------------- the recorder

struct Activity::State {
    std::shared_ptr<Sessions> sessions;
    std::unique_ptr<Subscription> levels;
    std::optional<ActivityRecord> record;
    std::vector<std::shared_ptr<std::function<void()>>> users;  // a user that has left is empty
};

class Activity::User : public Subscription {
public:
    User(std::shared_ptr<State> state, std::shared_ptr<std::function<void()>> changed)
        : state_(std::move(state)), changed_(std::move(changed)) {}
    ~User() override {
        auto& all = state_->users;
        all.erase(std::remove(all.begin(), all.end(), changed_), all.end());
        *changed_ = {};
        if (!all.empty()) return;
        state_->levels.reset();
        state_->record.reset();
    }

private:
    std::shared_ptr<State> state_;
    std::shared_ptr<std::function<void()>> changed_;
};

Activity::Activity(std::shared_ptr<Sessions> sessions) : state_(std::make_shared<State>()) {
    state_->sessions = std::move(sessions);
}

Activity::~Activity() = default;

std::unique_ptr<Subscription> Activity::Record(std::function<void()> changed) {
    State& s = *state_;
    s.users.push_back(std::make_shared<std::function<void()>>(std::move(changed)));
    auto user = std::make_unique<User>(state_, s.users.back());
    if (!s.record) {
        s.record.emplace(MeterClock());
        s.levels = s.sessions->SubscribeLevels([weak = std::weak_ptr<State>(state_)](const Levels& levels) {
            const std::shared_ptr<State> state = weak.lock();
            if (!state || !state->record) return;
            state->record->Add(levels);
            // Any of them may leave, or let another one in, when it is told.
            const auto users = state->users;
            for (const auto& changed : users) {
                const std::function<void()> tell = *changed;
                if (tell) tell();
            }
        });
    }
    return user;
}

bool Activity::Recording() const {
    return state_->record.has_value();
}

ActivitySnapshot Activity::Look() const {
    return state_->record ? state_->record->Look(MeterClock()) : ActivitySnapshot{};
}

}  // namespace mixbar::audio
