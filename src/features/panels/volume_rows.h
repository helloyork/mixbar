// What the volume panel shows about the programs, and what its faders and buttons set: which rows there are
// and in which order, one volume for a program that has several, which lists of sessions to believe while
// a change is on its way, and what Solo has to do with each. It decides and does nothing, so that it can be
// tested without sound.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "audio/sessions.h"
#include "features/solo.h"

namespace mixbar {

struct VolumeRow {
    std::wstring key;  // audio::Program::key
    std::wstring name;
    std::wstring path;  // the executable, for its icon; empty for the system sounds
    bool system = false;
    bool front = false;  // the program the user is working with
    bool gone = false;   // it has exited; the row only keeps the others in their places
    bool muted = false;
    bool silenced = false;   // it is muted because of Solo; else the user has done it
    bool solo = false;       // Solo is for this one
    bool soundless = false;  // and it has nothing to play with at the moment: no volume, no mute
    float volume = 0;  // of its loudest-set session, 0 to 1
    float level = 0;   // what is heard of it, 0 to 1, as a part of `volume`: see LevelSlider::SetLevel
};

// The rows. The program in front comes first, then those that play something, then the rest, each by name, and
// the system sounds last. A program that is muted, or turned down to nothing, plays on in this sense: muting it
// does not move it away.
class VolumeRows {
public:
    struct Entry : VolumeRow {
        struct Member {
            std::wstring instance;  // audio::Session::instance
            float volume = 0;
            float share = 1;     // of the program's volume: 1 for the loudest-set session
            bool silent = false;  // `volume` is 0 because all of them were turned down to nothing together
        };
        std::vector<Member> members;
        bool active = false;
        double played = -1e9;  // when something was last to be heard, muted or not
        bool unsent = false;   // it was changed, and the change is still with us
        uint64_t ticket = 0;   // of the last change that was sent: older lists do not have it yet
        int rank = -1;
    };

    // The sessions as they are. `now` is in seconds. `peaks`: the peaks in it are from now, as with Sessions::Read. While
    // Solo is on there is a row for its program, also when it has no session: who else would say why all are silent?
    void Update(const audio::Listing& list, double now, bool peaks, const SoloStatus* solo = nullptr);
    // The program the user is working with, from the next Update on; an empty target for none.
    void SetFront(const audio::Target& front) {
        front_ = front;
        frontKnown_ = true;
    }

    // Puts the rows in order. With `hold` every row stays where it is, because the pointer is among them: new
    // programs are added at the end, and the rows of those that have exited remain. The first time after
    // Reopen that both the peaks and the program in front are known, the order is made in any case: whoever
    // opened the panel has not aimed at anything yet. Returns whether anything moved, came or went.
    bool Arrange(double now, bool hold);
    // The panel comes into view again: what was known is a start, and nothing sounds until it is heard.
    void Reopen();

    const std::vector<Entry>& Rows() const { return rows_; }
    // A stream is running somewhere, so there are peaks to ask for.
    bool Playing() const;

    // The changes that set a program's volume: all its sessions, which keep what they are relative to each other,
    // also through nothing and back. Shown at once.
    std::vector<audio::Change> SetVolume(const std::wstring& key, float volume);
    // Every session of the program.
    std::vector<audio::Change> SetMuted(const std::wstring& key, bool muted);
    // All changes up to here have been given to Sessions::Apply, which returned this ticket. Until then, and in
    // lists from before it, the program shows what was set here.
    void Sent(uint64_t ticket);

private:
    Entry* Find(const std::wstring& key);
    static void Adopt(Entry& row, const std::vector<const audio::Session*>& sessions);

    std::vector<Entry> rows_;
    audio::Target front_;
    bool frontKnown_ = false, peaksKnown_ = false, arranged_ = false;
    bool changed_ = false;  // a row has come, gone or been renamed since the last Arrange
};

}  // namespace mixbar
