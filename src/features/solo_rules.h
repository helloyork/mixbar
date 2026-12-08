// What Solo does to which session, decided over a list of sessions and nothing else.
//
// Solo mutes everybody's sound but one program's, and the promise is that ending it puts back exactly
// what it took. The difficulty is that others touch the same switches meanwhile: the user in the volume
// mixer, programs that come and go, and Windows itself, which remembers a mute by device and executable
// and gives it to the next process that plays. So the rules keep a record of every mute that is Solo's
// own, and a record goes away only when the session it is about has been seen unmuted again.
//
// Step is called with the sessions whenever something may have changed. It never assumes that a change
// it asked for has happened; it goes by the next list.
#pragma once

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "audio/sessions.h"
#include "core/json.h"

namespace mixbar {

class SoloRules {
public:
    // Everybody but `target` is muted from the next Step on.
    void Start(const audio::Target& target);
    // What Solo muted is given back from the next Step on.
    void Stop();
    bool On() const { return on_; }
    const audio::Target& Target() const { return target_; }

    // What to change now. Records of new mutes exist before it returns: store them (Save) before
    // carrying the changes out, so that a crash in between loses nothing.
    std::vector<audio::Change> Step(const std::vector<audio::Session>& sessions);
    // The records could not be stored: takes the mutes out of what Step has just returned, and forgets that it ever
    // decided on them. The next Step does so again.
    void TakeBackMutes(std::vector<audio::Change>* changes);

    // Whether there are mutes of Solo's still to undo: every one while it is on, and afterwards those
    // of programs that are not running or whose device is gone.
    bool Owes() const { return !records_.empty(); }
    size_t Records() const { return records_.size(); }

    // After the target's process has ended: goes on with another process of the same program that has
    // sound, if there is one.
    bool GoOnWithAnother(const std::vector<audio::Session>& sessions);

    json::Value Save() const;
    // Takes over what an earlier run still owes. Records about an executable for which `exists` says no
    // are dropped: that program will not play again (updates put many into a new folder).
    void Load(const json::Value& saved, const std::function<bool(const std::wstring& path)>& exists);

private:
    struct Record {  // a mute of ours
        std::wstring identifier, instance;
        std::wstring path;  // the executable that plays, to tell whether it still exists
        std::wstring name;  // for people reading the file
    };
    enum class Kind {
        Target,  // the program that is heard
        Ours,    // muted by us; there is a record
        Theirs,  // as somebody else wants it: muted before us, or unmuted since
    };
    struct Seen {
        Kind kind;
        bool muted;
    };

    bool Recorded(const std::wstring& instance) const;
    bool RecordedSibling(const std::wstring& identifier) const;
    bool IsOurs(const audio::Session& s) const;
    void AddRecord(const audio::Session& s);
    void GiveBack(const std::vector<const audio::Session*>& sessions, std::vector<audio::Change>* changes);

    bool on_ = false;
    audio::Target target_;
    std::vector<Record> records_;
    // Sessions that share an identifier with a record and yet are none of ours: the second window of a
    // player, muted by its user before Solo. Instance to identifier; empty when there are no records.
    std::map<std::wstring, std::wstring> theirs_;
    std::map<std::wstring, Seen> seen_;     // by instance, since Start
    std::set<std::wstring> unmutedByHand_;  // programs, since Start: what they open next is left alone too
    std::map<std::wstring, int> tries_;     // by instance: how often we asked for it to be unmuted
};

}  // namespace mixbar
