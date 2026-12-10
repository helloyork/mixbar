// The computer itself, as setup::Machine: files, the Start menu, the entry in Apps, running Mixbars.
#pragma once

#include <memory>

#include "setup/install.h"

namespace mixbar::setup {

// COM must be initialised on the calling thread (for the Start menu entry).
std::unique_ptr<Machine> RealMachine();

// The setup program's resources: the icon, and the mixbar.exe it carries.
inline constexpr int kIconId = 1;
inline constexpr int kMixbarId = 101;

}  // namespace mixbar::setup
