#include "features/panels/volume_rows.h"

#include <algorithm>
#include <cmath>

namespace mixbar {

namespace {

// A program that falls silent keeps its place this long: between two pieces, or two sentences.
constexpr double kLingerSeconds = 10;
// Two volumes this close are the same: what Windows makes of a volume and back again.
constexpr float kSame = 0.0005f;

int Compare(const std::wstring& a, const std::wstring& b) {
    const int order = CompareStringEx(LOCALE_NAME_USER_DEFAULT, NORM_IGNORECASE | SORT_DIGITSASNUMBERS, a.c_str(), -1,
                                      b.c_str(), -1, nullptr, nullptr, 0);
    return order ? order - CSTR_EQUAL : a.compare(b);
}

}  // namespace

VolumeRows::Entry* VolumeRows::Find(const std::wstring& key) {
    for (Entry& row : rows_)
        if (row.key == key) return &row;
    return nullptr;
}

void VolumeRows::Adopt(Entry& row, const std::vector<const audio::Session*>& sessions) {
    float most = 0;
    for (const audio::Session* s : sessions) most = std::max(most, s->volume);
    std::vector<Entry::Member> members;
    members.reserve(sessions.size());
    for (const audio::Session* s : sessions) {
        const auto old = std::find_if(row.members.begin(), row.members.end(),
                                      [&](const Entry::Member& m) { return m.instance == s->instance; });
        Entry::Member now{s->instance, s->volume};
        const bool known = old != row.members.end();
        if (most <= 0) {
            now.silent = true;
            if (known) now.share = old->share;
        } else if (s->volume <= 0) {
            // Turned down to nothing with all the others, it comes back with them. By itself, it stays there.
            now.silent = known && old->silent;
            now.share = now.silent ? old->share : 0;
        } else if (known && std::fabs(s->volume - old->share * most) < kSame) {
            now.share = old->share;
        } else {
            now.share = s->volume / most;
        }
        members.push_back(std::move(now));
    }
    row.members = std::move(members);
    row.volume = most;
}

void VolumeRows::Update(const audio::Listing& list, double now, bool peaks) {
    peaksKnown_ |= peaks;
    std::vector<bool> there(rows_.size(), false);
    for (const audio::Program& p : list.programs) {
        Entry* row = Find(p.key);
        if (!row) {
            rows_.emplace_back().key = p.key;
            row = &rows_.back();
            changed_ = true;
        } else if (const size_t at = row - rows_.data(); at < there.size()) {
            there[at] = true;
        }
        changed_ |= row->gone || row->name != p.name;
        row->name = p.name;
        row->path = p.path;
        row->system = p.system;
        row->gone = false;
        row->active = p.active;

        std::vector<const audio::Session*> sessions;
        for (const size_t i : p.sessions) sessions.push_back(&list.sessions[i]);
        if (!row->unsent && list.applied >= row->ticket) {
            Adopt(*row, sessions);
            row->muted = p.muted;
        }
        if (peaks) {
            float heard = 0, most = 0;
            for (const audio::Session* s : sessions) {
                if (s->active && s->peak >= audio::kAudible) row->played = now;
                if (s->active && !s->muted) heard = std::max(heard, s->peak * s->volume);
                most = std::max(most, s->volume);
            }
            row->level = most > 0 && heard >= audio::kAudible ? std::min(1.0f, heard / most) : 0;
        } else if (!p.active) {
            row->level = 0;  // and nobody asks for its peak any more
        }
        if (row->muted) row->level = 0;
    }
    for (size_t i = 0; i < there.size(); ++i) {
        if (there[i] || rows_[i].gone) continue;
        rows_[i].gone = true;
        rows_[i].active = false;
        rows_[i].level = 0;
        changed_ = true;
    }

    const std::vector<size_t> its = front_ ? audio::SessionsOf(front_, list.sessions) : std::vector<size_t>{};
    for (Entry& row : rows_) row.front = !its.empty() && !row.gone && row.key == list.sessions[its.front()].program;
}

bool VolumeRows::Arrange(double now, bool hold) {
    if (hold && arranged_) return std::exchange(changed_, false);
    changed_ |= std::erase_if(rows_, [](const Entry& r) { return r.gone; }) > 0;
    for (Entry& row : rows_) {
        const int rank = row.system ? 3 : row.front ? 0 : now - row.played < kLingerSeconds ? 1 : 2;
        changed_ |= rank != row.rank;
        row.rank = rank;
    }
    arranged_ = frontKnown_ && peaksKnown_;
    if (!changed_) return false;
    changed_ = false;
    std::sort(rows_.begin(), rows_.end(), [](const Entry& a, const Entry& b) {
        if (a.rank != b.rank) return a.rank < b.rank;
        const int names = Compare(a.name, b.name);
        return names ? names < 0 : a.key < b.key;
    });
    return true;
}

void VolumeRows::Reopen() {
    frontKnown_ = peaksKnown_ = arranged_ = false;
    for (Entry& row : rows_) {
        row.level = 0;
        row.active = false;
    }
    std::erase_if(rows_, [](const Entry& r) { return r.gone; });
}

bool VolumeRows::Playing() const {
    return std::any_of(rows_.begin(), rows_.end(), [](const Entry& r) { return r.active; });
}

std::vector<audio::Change> VolumeRows::SetVolume(const std::wstring& key, float volume) {
    std::vector<audio::Change> changes;
    Entry* row = Find(key);
    if (!row || row->gone || std::isnan(volume)) return changes;
    volume = std::clamp(volume, 0.0f, 1.0f);
    float most = 0;  // the session that had a share of 1 may have ended
    for (const Entry::Member& m : row->members) most = std::max(most, m.share);
    for (Entry::Member& m : row->members) {
        if (most <= 0) m.share = 1;
        m.volume = volume * (most > 0 ? m.share / most : 1);
        m.silent = volume <= 0;
        changes.push_back({m.instance, std::nullopt, m.volume});
    }
    row->volume = volume;
    row->unsent = true;
    return changes;
}

std::vector<audio::Change> VolumeRows::SetMuted(const std::wstring& key, bool muted) {
    std::vector<audio::Change> changes;
    Entry* row = Find(key);
    if (!row || row->gone) return changes;
    for (const Entry::Member& m : row->members) changes.push_back({m.instance, muted, std::nullopt});
    row->muted = muted;
    if (muted) row->level = 0;
    row->unsent = true;
    return changes;
}

void VolumeRows::Sent(uint64_t ticket) {
    for (Entry& row : rows_) {
        if (!row.unsent) continue;
        row.unsent = false;
        row.ticket = ticket;
    }
}

}  // namespace mixbar
