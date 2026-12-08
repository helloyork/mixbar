// mixbar.exe --show-notices <n>: what notices cost, measured in the running program.
#pragma once

#include "ui/notice_card.h"

namespace mixbar::ui {

// Shows this many notices one after the other, most of them in place of the last, every tenth after the
// card has gone; loses the graphics device once on the way. Then logs how long Show took, what the process
// holds after the first notice and after the last, and the CPU time of ten seconds with nothing to do.
// It goes on from the message loop; `card` must outlive it. Run it on a hidden desktop.
void StartNoticeCheck(NoticeCard& card, int count);

}  // namespace mixbar::ui
