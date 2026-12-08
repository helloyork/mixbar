// The programs that play media, as Windows knows them: the same ones its volume flyout shows, whatever
// they are (a music player, a video in a browser). Who they are, what they play, and telling them to
// pause, go on or skip.
//
// It costs nothing until it is used. The first subscription or command starts a thread, and only that
// thread loads and talks to the Windows Runtime, so a player that does not answer holds up nobody else.
// The thread ends with the last subscription, once the commands given to it are done.
//
// UI thread only, and it calls back on the UI thread.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "media/player.h"

namespace mixbar::media {

enum class Detail {
    Basic,   // everything but the covers
    Covers,  // the covers too: a few hundred kilobytes read from the player for each piece
};

// How a command ended.
struct Outcome {
    enum class Kind {
        Done,
        NoPlayer,     // nothing to send it to
        NotPossible,  // the player does not take this command at the moment
        Refused,      // it was asked and said no, or did not answer
    } kind = Kind::NoPlayer;
    std::wstring player;  // the name of the player it was meant for; empty when there was none in particular
};

class Players {
    struct Hub;

public:
    // `visible` limits it to the players whose id it accepts; the others might as well not be running.
    // For checks on a computer in use, which must not be able to reach the players of whoever uses it. Called on
    // the worker thread.
    explicit Players(std::function<bool(const std::wstring& id)> visible = {});
    ~Players();
    Players(const Players&) = delete;
    Players& operator=(const Players&) = delete;

    // Lasts as long as the object. Nothing is called after it has gone, and it may go from inside the call.
    class Subscription {
    public:
        Subscription() = default;
        ~Subscription() { Reset(); }
        Subscription(Subscription&& o) noexcept : hub_(std::move(o.hub_)), id_(std::exchange(o.id_, 0)) {}
        Subscription& operator=(Subscription&& o) noexcept {
            if (this != &o) {
                Reset();
                hub_ = std::move(o.hub_);
                id_ = std::exchange(o.id_, 0);
            }
            return *this;
        }
        void Reset();
        explicit operator bool() const { return id_ != 0; }

    private:
        friend class Players;
        std::weak_ptr<Hub> hub_;
        int id_ = 0;
    };

    // `changed` is called with the first state as soon as it is known (some milliseconds later, never from
    // inside Subscribe), and then each time something in it or in the choice of player changes. A player
    // that plays on does not change: use PositionAt for a moving position.
    [[nodiscard]] Subscription Subscribe(Detail detail, std::function<void(const State&)> changed);

    // The latest state; not known while nobody is subscribed.
    const State& Now() const;

    // Which program commands go to when none is named: a PlayerRef::id, or empty for the one Windows sends
    // the media keys to. Target in player.h has the rule.
    void Choose(std::wstring id);
    const std::wstring& Chosen() const;
    const Player* Current() const { return Target(Now(), Chosen()); }

    // Sends a command and returns at once; commands are carried out one after the other. They need no
    // subscription: the player is looked up at that moment, as are its abilities. `position` is for Seek.
    using Done = std::function<void(const Outcome&)>;
    void Send(Command command, Done done = {}, Milliseconds position = {});
    void SendTo(const PlayerRef& player, Command command, Done done = {}, Milliseconds position = {});

private:
    std::shared_ptr<Hub> hub_;
};

}  // namespace mixbar::media
