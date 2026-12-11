// What is known about the programs that play media, and what follows from it: which of them is meant,
// what play/pause would do to it, where in the piece it is. Plain data and arithmetic; players.h gets
// the data from Windows.
#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace mixbar::media {

using Clock = std::chrono::system_clock;
using Milliseconds = std::chrono::milliseconds;

enum class Playback {
    Stopped,
    Paused,
    Playing,
    Changing,  // between two pieces, or still loading
};

// What a player says it can be told to do at the moment. Players change this all the time: many allow
// Play only while paused, and Next only while there is something next.
struct Abilities {
    bool play = false;
    bool pause = false;
    bool toggle = false;
    bool next = false;
    bool previous = false;
    bool seek = false;
    bool operator==(const Abilities&) const = default;
};

// A picture as the player handed it over, still encoded (PNG, JPEG, ...).
using Cover = std::vector<uint8_t>;

// Names one player for a command. `id` is the application user model id that Windows knows the program
// by ("Spotify.exe", "MSEdge", "Microsoft.ZuneMusic_8wekyb3d8bbwe!Microsoft.ZuneMusic"). It outlives the
// program, so it is what settings.json holds. A program that plays two things at once is listed
// twice under one id; `nth` tells them apart while it runs.
struct PlayerRef {
    std::wstring id;
    int nth = 0;
    bool operator==(const PlayerRef&) const = default;
};

struct Player {
    PlayerRef ref;
    std::wstring name;  // the program, as people know it: 「Spotify」
    std::wstring title, artist, album;  // any of them may be empty
    std::shared_ptr<const Cover> cover;  // null when there is none or nobody asked for covers

    Playback playback = Playback::Stopped;
    Abilities can;

    // Where it was at `asOf`. Players report this every few seconds at best: ask PositionAt for now.
    Milliseconds position{0};
    Milliseconds duration{0};  // zero when unknown, as with a live stream
    Clock::time_point asOf{};  // the epoch when the player never said
    double rate = 1.0;

    bool operator==(const Player& other) const;  // compares covers by content
};

struct State {
    bool known = false;  // false until the first answer from Windows, and whenever nobody is subscribed
    std::vector<Player> players;
    int system = -1;  // the player Windows sends the media keys to, as an index; -1 for none
    bool operator==(const State&) const = default;
};

// The player that commands go to and that "now playing" is about; null when there is none.
// With `chosen` (a PlayerRef::id), that program or nothing: whoever picked their music player does
// not want a video in the browser to stop instead because the music player is closed. Without, the one
// Windows sends the media keys to; should it name none, one that is playing, or else the first.
const Player* Target(const State& state, const std::wstring& chosen);

// What play/pause does to a player now.
enum class PlayPause {
    Nothing,  // there is no player, or it can be told neither
    Play,
    Pause,
};
PlayPause PlayPauseFor(const Player* player);

enum class Command { PlayPause, Play, Pause, Next, Previous, Seek };

// Whether the player accepts the command now. Play and Pause also count as accepted when the player
// only has a toggle and the toggle would do it.
bool Accepts(const Player& player, Command command);

// Where in the piece the player is at `now`: what it last reported, carried on at its rate while it
// plays. Never beyond the end, and never before the beginning.
Milliseconds PositionAt(const Player& player, Clock::time_point now);

// One line for what is playing, the most telling part first: "Title - Artist", or whatever there is of it;
// the player's name when it says nothing about the piece.
std::wstring NowPlaying(const Player& player);

// 「3:07」, 「1:02:45」.
std::wstring FormatTime(Milliseconds time);

}  // namespace mixbar::media
