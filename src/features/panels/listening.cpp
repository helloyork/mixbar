#include "features/panels/listening.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "audio/devices.h"
#include "core/log.h"

namespace mixbar {

// ---------------------------------------------------------------- the record

namespace {

// One of those who record, counted.
class User : public audio::Subscription {
public:
    User(std::unique_ptr<audio::Subscription> record, std::shared_ptr<int> users)
        : record_(std::move(record)), users_(std::move(users)) {
        ++*users_;
    }
    ~User() override { --*users_; }

private:
    const std::unique_ptr<audio::Subscription> record_;
    const std::shared_ptr<int> users_;
};

class Outputs : public audio::Subscription {
public:
    explicit Outputs(std::function<void(bool)> changed)
        : watch_([changed = std::move(changed)](const audio::OutputList& list) { changed(!list.empty()); }) {}

private:
    audio::OutputWatch watch_;
};

}  // namespace

Listening::Listening(std::shared_ptr<audio::Sessions> sessions) : sessions_(std::move(sessions)), activity_(sessions_) {}

std::unique_ptr<audio::Subscription> Listening::Record(std::function<void()> changed) {
    return std::make_unique<User>(activity_.Record(std::move(changed)), users_);
}

std::unique_ptr<audio::Subscription> Listening::WatchOutputs(std::function<void(bool)> changed) {
    return std::make_unique<Outputs>(std::move(changed));
}

float LoudnessShare(float heard) {
    constexpr float kFloorDb = -70;
    if (!(heard > 0)) return 0;
    return std::clamp(1 - 20 * std::log10(heard) / kFloorDb, 0.0f, 1.0f);
}

// ---------------------------------------------------------------- muting

namespace {

const audio::Program* Find(const audio::Listing& list, const std::wstring& program) {
    const auto at = std::find_if(list.programs.begin(), list.programs.end(), [&](const audio::Program& p) { return p.key == program; });
    return at == list.programs.end() ? nullptr : &*at;
}

constexpr wchar_t kSilent = 0xE992;  // Volume0

}  // namespace

void ProgramMutes::Watch(std::function<void()> changed) {
    changed_ = std::move(changed);
    watch_ = sessions_->Subscribe([this](const audio::Listing& list) { Take(list); });
}

void ProgramMutes::Unwatch() {
    watch_.reset();
    changed_ = {};
    // By the next time anybody may have changed anything.
    known_ = false;
    list_ = {};
    wishes_.clear();
}

void ProgramMutes::Take(const audio::Listing& list) {
    list_ = list;
    known_ = true;
    std::erase_if(wishes_, [&](const auto& w) { return list.applied >= w.second.ticket; });
    // Unmuted, here or elsewhere: no longer ours. One that has exited may come back, and Windows will have it muted.
    std::erase_if(here_, [&](const auto& h) { return Of(h.first) == State::Heard; });
    if (const auto changed = changed_) changed();
}

ProgramMutes::State ProgramMutes::Of(const std::wstring& program) const {
    if (!known_) return here_.contains(program) ? State::Muted : State::Unknown;
    if (const auto wish = wishes_.find(program); wish != wishes_.end()) return wish->second.muted ? State::Muted : State::Heard;
    const audio::Program* p = Find(list_, program);
    return !p ? State::Gone : p->muted ? State::Muted : State::Heard;
}

void ProgramMutes::Toggle(const Who& who) {
    const State now = Of(who->program);
    const audio::Program* p = Find(list_, who->program);
    if (!p || now == State::Unknown || now == State::Gone) return;
    const bool mute = now != State::Muted;
    std::vector<audio::Change> changes;
    for (size_t i : p->sessions) changes.push_back({list_.sessions[i].instance, mute, {}});
    const uint64_t ticket = sessions_->Apply(
        std::move(changes), [notices = &notices_, alive = std::weak_ptr<int>(alive_), who, mute](const audio::Listing& list) {
            const audio::Program* after = Find(list, who->program);
            const bool done = !after || after->muted == mute;
            Log(L"panel: mute=%d %ls%ls", mute, who->name.c_str(), done ? L"" : L", which did not work");
            if (!done && !alive.expired())
                notices->Show({who->name, mute ? L"没能静音" : L"没能取消静音", who->path, kSilent, ui::Notice::Tone::Quiet});
        });
    wishes_[who->program] = {ticket, mute};
    if (mute) here_[who->program] = who;
    else here_.erase(who->program);
    if (const auto changed = changed_) changed();
}

std::vector<ProgramMutes::Who> ProgramMutes::MutedHere() const {
    std::vector<Who> all;
    for (const auto& [program, who] : here_)
        if (Of(program) == State::Muted) all.push_back(who);
    return all;
}

// ---------------------------------------------------------------- the order

const std::vector<CalmRows::Row>& CalmRows::Arrange(const std::vector<Who>& ranked, const std::vector<Who>& kept, double now,
                                                    bool hold) {
    const auto at = [](auto& rows, const Who& who) {
        return std::find_if(rows.begin(), rows.end(), [&](const Row& r) { return r.who->program == who->program; });
    };
    std::vector<Row> before;
    before.swap(rows_);
    for (Row& r : before)
        if (r.left < 0) r.left = now;
    if (hold) {
        rows_ = std::move(before);
    } else {
        for (const Who& who : ranked) rows_.push_back({who});
        // Each that stays comes after the one it came after.
        for (size_t i = 0; i < before.size(); ++i) {
            if (at(rows_, before[i].who) != rows_.end() || now - before[i].left >= stay_) continue;
            auto place = rows_.begin();
            for (size_t j = i; j-- > 0;)
                if (const auto above = at(rows_, before[j].who); above != rows_.end()) {
                    place = above + 1;
                    break;
                }
            rows_.insert(place, before[i]);
        }
    }
    for (const Who& who : ranked) {
        const auto row = at(rows_, who);
        if (row == rows_.end()) rows_.push_back({who});
        else *row = {who};
    }
    for (const Who& who : kept)
        if (at(rows_, who) == rows_.end()) rows_.push_back({who, now - stay_});
    return rows_;
}

}  // namespace mixbar
