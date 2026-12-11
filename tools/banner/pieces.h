// The pieces of the banner's wall, drawn by Mixbar's own panels, wheel, notices and widgets with made-up data, each on
// its own transparent layer with its own shadow.
#pragma once

#include <string>

#include "sheet.h"
#include "ui/geometry.h"
#include "ui/notice.h"

enum class Piece {
    Volume,        // App volume: Microsoft Edge, Windows Explorer muted, Windows Media Player
    VolumeSolo,    // the same, with Solo on Microsoft Edge
    VolumeMuted,   // the same, all of it muted
    Outputs,       // four devices, the headphones in use, the digital output left out of the wheel's switching
    OutputsMany,   // fourteen lines of an audio interface
    Media,         // a track with its cover
    MediaArt,      // the same, tall enough for the cover to be large
    MediaLong,     // a long title, paused, with the cover large
    MediaLive,     // a stream without a cover
    History,       // Sound history of an evening
    HistoryMany,   // the same with twelve apps
    Live,          // Live sources of twelve apps
    LiveHours,     // Live sources that have sounded for hours
    Replay,        // Replay buffer after saving
    ReplayBegun,   // Replay buffer eleven seconds after it began, nothing saved yet
    Settings,      // Settings
    Widgets,       // Widgets with five waveforms
    WidgetCard,    // the settings of a waveform
};

// The photo the media panels show as the cover (any picture WIC reads), instead of the drawn one. Never checked in.
void SetCover(const std::wstring& path);

// Draws the piece `size` DIPs large, at `scale` pixels to a DIP, with the top left of its body on the whole pixel `at`.
// Its shadow falls round it. Returns how high it is in pixels: the widget card is as tall as it wants, whatever `size` says.
float DrawPiece(Sheet& sheet, Piece piece, mixbar::ui::Point at, mixbar::ui::Size size, float scale);

// A notice card, as large as it wants to be: its size in pixels, and the card itself with its top left on the whole pixel
// `at`.
mixbar::ui::Size MeasureNotice(const mixbar::ui::Notice& notice, float scale);
void DrawNotice(Sheet& sheet, const mixbar::ui::Notice& notice, mixbar::ui::Point at, float scale);

// The paths of programs whose icons the pieces show.
std::wstring EdgePath();
std::wstring MediaPlayerPath();

// The default wheel with Solo chosen and the master volume in the middle, its ring `diameter` pixels across, more or
// less, and its centre at `center`. Says on the centre the device name "Speakers", whatever this computer has.
bool DrawWheel(Sheet& sheet, mixbar::ui::Point center, float diameter, uint32_t accent);
