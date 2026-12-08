// The sectors that control whatever is playing: media.play_pause, media.next and media.previous.
//
// settings.json: media.player is the program they control (a PlayerRef::id); without it, the one that
// Windows sends the media keys to.
#pragma once

#include <memory>
#include <optional>

#include "features/feature.h"
#include "media/players.h"

namespace mixbar {

// `players` is shared with whatever else shows or controls players.
void RegisterMedia(Services& services, Actions& actions, std::shared_ptr<media::Players> players);

// How the play/pause sector looks: 「暂停」 or 「播放」, whichever it will do, and what is playing. `player` is
// the one it will do it to, or null when there is none or that is not known yet.
wheel::Item PlayPauseItem(const media::Player* player);

// The card for a command that did not work. None when it did: that can be heard.
std::optional<ui::Notice> MediaNotice(media::Command command, const media::Outcome& outcome);

}  // namespace mixbar
