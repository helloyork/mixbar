// What the panels 「刚才是谁」 and 「持续噪音源」 have in common, apart from how it looks: the record they share,
// muting a program from its row, and rows that stay where they are long enough to be clicked on.
//
// UI thread only.
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "audio/activity.h"
#include "audio/sessions.h"
#include "features/panels/time_words.h"
#include "ui/notice.h"

namespace mixbar {

// The record of who was heard. Both panels use one, so that having both open costs no more than one, and the
// second to be opened can look back as far as the first. Virtual for tests and pictures, which make it up.
class Listening {
public:
    explicit Listening(std::shared_ptr<audio::Sessions> sessions);
    virtual ~Listening() = default;

    // Records from the first of these until the last is gone; then everything is forgotten (audio::Activity).
    [[nodiscard]] virtual std::unique_ptr<audio::Subscription> Record(std::function<void()> changed);
    virtual bool Recording() const { return activity_.Recording(); }
    virtual audio::ActivitySnapshot Look() const { return activity_.Look(); }
    // More than one panel is recording: the record goes on when one of them is closed.
    virtual bool Shared() const { return *users_ > 1; }

    // Whether there is any output device: called soon, and when that changes.
    [[nodiscard]] virtual std::unique_ptr<audio::Subscription> WatchOutputs(std::function<void(bool any)> changed);
    // What the clock on the wall says now, and what it said so many milliseconds ago.
    virtual ClockTimes Clock(double msAgo) const { return ClockAgo(msAgo); }

    const std::shared_ptr<audio::Sessions>& Sessions() const { return sessions_; }

private:
    const std::shared_ptr<audio::Sessions> sessions_;
    audio::Activity activity_;
    const std::shared_ptr<int> users_ = std::make_shared<int>(0);
};

// What a panel says: the thing itself, and what is to be said about it.
struct NoteWords {
    std::wstring title, text;
};

// At the foot of both, instead of since when they record, while there is no output device. The record is still open and
// goes on by itself, but rows from before must not look as if somebody were listening.
inline constexpr wchar_t kNoOutputNow[] = L"没有输出设备，接上后自动接着记录";

// How far a sound goes up, or a meter to the right: 0 to 1. Even steps of loudness are even steps of length, from
// -70 dBFS up, which is the least that counts as a sound (audio::kAudible). Those people look for in these panels are
// often faint, and a linear scale hides them.
float LoudnessShare(float heard);

// Which programs are muted, and muting them, for rows that stand for programs. It follows the sessions only
// between Watch and Unwatch, while somebody can see the rows; what was muted here it remembers in between.
class ProgramMutes {
public:
    enum class State {
        Unknown,  // not read yet
        Heard,
        Muted,    // all of it
        Gone,     // it has no session: it has exited, and there is nothing to mute
    };
    using Who = std::shared_ptr<const audio::Source>;

    ProgramMutes(std::shared_ptr<audio::Sessions> sessions, ui::Notices& notices)
        : sessions_(std::move(sessions)), notices_(notices) {}

    void Watch(std::function<void()> changed);
    void Unwatch();

    State Of(const std::wstring& program) const;
    // Mutes the program, or takes that back. State is the new one at once. A notice says if it did not work.
    void Toggle(const Who& who);
    // What was muted here and still is. It is no longer heard, so nothing else keeps its row, and without the row
    // it could not be taken back.
    std::vector<Who> MutedHere() const;

private:
    struct Wish {
        uint64_t ticket = 0;  // of the Apply; lists from before it do not know yet
        bool muted = false;
    };
    void Take(const audio::Listing& list);

    const std::shared_ptr<audio::Sessions> sessions_;
    ui::Notices& notices_;
    std::unique_ptr<audio::Subscription> watch_;
    std::function<void()> changed_;
    audio::Listing list_;
    bool known_ = false;
    std::map<std::wstring, Wish> wishes_;  // by program, until a list has them in it
    std::map<std::wstring, Who> here_;
    const std::shared_ptr<int> alive_ = std::make_shared<int>(0);
};

// The order of rows that stand for programs. Who comes first is for the caller to say; this keeps the rows calm:
//  - One that drops out stays where it is for a while. A program that beeps every few seconds keeps its place
//    instead of coming and going, and one that was just muted is still under the pointer, to be taken back.
//  - While the hand is on the rows, none of them moves or goes. New ones are added at the end.
//  - Those to be kept go to the end once they have dropped out.
class CalmRows {
public:
    using Who = std::shared_ptr<const audio::Source>;
    struct Row {
        Who who;
        double left = -1;  // when it dropped out; negative while it is among the ranked
    };

    explicit CalmRows(double stayMs) : stay_(stayMs) {}

    const std::vector<Row>& Arrange(const std::vector<Who>& ranked, const std::vector<Who>& kept, double now, bool hold);
    const std::vector<Row>& Rows() const { return rows_; }

private:
    double stay_;
    std::vector<Row> rows_;
};

}  // namespace mixbar
