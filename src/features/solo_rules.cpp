#include "features/solo_rules.h"

#include <algorithm>

namespace mixbar {

using audio::Change;
using audio::Session;

namespace {

// A session that will not be unmuted must not keep us asking for ever. The record stays, and the next
// start of Mixbar tries again.
constexpr int kTries = 3;

}  // namespace

void SoloRules::Start(const audio::Target& target, const std::wstring& program) {
    on_ = true;
    target_ = target;
    program_ = program;
    seen_.clear();
    unmutedByHand_.clear();
    tries_.clear();
}

void SoloRules::Stop() {
    on_ = false;
    tries_.clear();
}

bool SoloRules::IsTarget(const Session& s) const {
    return program_.empty() ? audio::BelongsTo(target_, s) : s.program == program_;
}

bool SoloRules::Recorded(const std::wstring& instance) const {
    return std::any_of(records_.begin(), records_.end(), [&](const Record& r) { return r.instance == instance; });
}

bool SoloRules::RecordedSibling(const std::wstring& identifier) const {
    return std::any_of(records_.begin(), records_.end(), [&](const Record& r) { return r.identifier == identifier; });
}

// Whether a muted session is muted because of us. Directly, or because it started under an identifier
// that we had muted: Windows gave it that mute.
bool SoloRules::IsOurs(const Session& s) const {
    return Recorded(s.instance) || (RecordedSibling(s.identifier) && !theirs_.count(s.instance));
}

void SoloRules::AddRecord(const Session& s) {
    if (!Recorded(s.instance)) records_.push_back({s.identifier, s.instance, s.path, s.name});
    theirs_.erase(s.instance);
}

// Unmutes what we muted among these sessions, and forgets the records that are settled. Those are the
// ones whose identifier has a session that can be heard again and none that is still muted by us; a
// record without any session stays, because Windows still has that mute on file. `muted` are the identifiers
// of other sessions that we keep muted: two apps can play from the same executable (a web runtime), and then
// they share one.
void SoloRules::GiveBack(const std::vector<const Session*>& sessions, std::set<std::wstring> muted,
                         std::vector<Change>* changes) {
    std::set<std::wstring> heard;
    for (const Session* s : sessions) {
        if (!IsOurs(*s)) continue;
        (s->muted ? muted : heard).insert(s->identifier);
        if (s->muted && tries_[s->instance]++ < kTries) changes->push_back({s->instance, false, {}});
    }
    records_.erase(std::remove_if(records_.begin(), records_.end(),
                                  [&](const Record& r) { return heard.count(r.identifier) && !muted.count(r.identifier); }),
                   records_.end());
}

std::vector<Change> SoloRules::Step(const std::vector<Session>& sessions) {
    std::vector<Change> changes;
    std::vector<const Session*> giveBack;
    if (!on_) {
        for (const Session& s : sessions) giveBack.push_back(&s);
        GiveBack(giveBack, {}, &changes);
        if (records_.empty()) theirs_.clear();
        return changes;
    }

    // Judged by the records there were before this list, so that the order of the list does not matter:
    // of two windows of one player, the one muted before Solo must not look like ours because the other
    // has just been recorded.
    std::set<std::wstring> ours, live;
    for (const Session& s : sessions) {
        live.insert(s.instance);
        if (IsOurs(s)) ours.insert(s.instance);
    }

    for (const Session& s : sessions) {
        if (const auto it = seen_.find(s.instance); it != seen_.end()) {
            Seen& known = it->second;
            if (known.kind == Kind::Target) {
                giveBack.push_back(&s);
            } else if (known.muted && !s.muted) {
                // We never unmute these while Solo is on, so the user did. From here on it is theirs, and
                // so is what Windows has on file: records of processes that ran before this one and are
                // gone are settled with it.
                known.kind = Kind::Theirs;
                unmutedByHand_.insert(s.program);
                records_.erase(std::remove_if(records_.begin(), records_.end(),
                                              [&](const Record& r) {
                                                  return r.instance == s.instance ||
                                                         (r.identifier == s.identifier && !live.count(r.instance));
                                              }),
                               records_.end());
                theirs_[s.instance] = s.identifier;
            }
            known.muted = s.muted;
            continue;
        }
        if (IsTarget(s)) {
            seen_[s.instance] = {Kind::Target, s.muted};
            // It may be muted by a Solo that ended while this program was not running, or a moment ago. Else it is the
            // user who does not want to hear it.
            giveBack.push_back(&s);
            if (s.muted && !ours.count(s.instance)) theirs_[s.instance] = s.identifier;
        } else if (s.muted && !ours.count(s.instance)) {
            seen_[s.instance] = {Kind::Theirs, true};
            theirs_[s.instance] = s.identifier;
        } else if (!s.muted && unmutedByHand_.count(s.program)) {
            seen_[s.instance] = {Kind::Theirs, false};
            theirs_[s.instance] = s.identifier;
        } else {
            AddRecord(s);
            seen_[s.instance] = {Kind::Ours, true};
            if (!s.muted) changes.push_back({s.instance, true, {}});
        }
    }
    std::set<std::wstring> muted;
    for (const Session& s : sessions)
        if (const auto it = seen_.find(s.instance); it != seen_.end() && it->second.kind == Kind::Ours) muted.insert(s.identifier);
    GiveBack(giveBack, std::move(muted), &changes);
    return changes;
}

void SoloRules::TakeBackMutes(std::vector<Change>* changes) {
    std::erase_if(*changes, [this](const Change& c) {
        if (!c.muted || !*c.muted) return false;
        std::erase_if(records_, [&](const Record& r) { return r.instance == c.instance; });
        seen_.erase(c.instance);
        return true;
    });
}

bool SoloRules::GoOnWithAnother(const std::vector<Session>& sessions) {
    for (const Session& s : sessions) {
        // The process to wait for is the one that answers for the sound, where Solo is for a program as it is listed.
        const DWORD pid = program_.empty() ? s.pid : s.owner;
        if (pid == target_.pid || !(program_.empty() ? audio::SamePath(s.path, target_.path) : s.program == program_)) continue;
        target_.pid = pid;
        return true;
    }
    return false;
}

json::Value SoloRules::Save() const {
    json::Value out = json::Value::Object();
    if (records_.empty()) return out;
    json::Value muted = json::Value::Array(), left = json::Value::Array();
    for (const Record& r : records_) {
        json::Value v = json::Value::Object();
        v.Set(L"name", r.name);
        v.Set(L"path", r.path);
        v.Set(L"session", r.identifier);
        v.Set(L"instance", r.instance);
        muted.Append(std::move(v));
    }
    for (const auto& [instance, identifier] : theirs_) {
        if (!RecordedSibling(identifier)) continue;
        json::Value v = json::Value::Object();
        v.Set(L"session", identifier);
        v.Set(L"instance", instance);
        left.Append(std::move(v));
    }
    out.Set(L"muted", std::move(muted));
    if (!left.Items().empty()) out.Set(L"left", std::move(left));
    return out;
}

void SoloRules::Load(const json::Value& saved, const std::function<bool(const std::wstring&)>& exists) {
    records_.clear();
    theirs_.clear();
    for (const json::Value& v : saved[L"muted"].Items()) {
        Record r{v[L"session"].AsString(), v[L"instance"].AsString(), v[L"path"].AsString(), v[L"name"].AsString()};
        if (r.identifier.empty() || (!r.path.empty() && !exists(r.path))) continue;
        records_.push_back(std::move(r));
    }
    for (const json::Value& v : saved[L"left"].Items()) theirs_[v[L"instance"].AsString()] = v[L"session"].AsString();
}

}  // namespace mixbar
