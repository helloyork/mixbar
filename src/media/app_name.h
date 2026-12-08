#pragma once

#include <string>

namespace mixbar::media {

// The name people know a program by, from its application user model id: what Start calls it; or, for a
// desktop program that Windows identifies by its file ("foobar2000.exe"), the description in that
// file, as long as it is running; or else the id without ".exe". Reads files and the shell's list of
// programs, so not for the UI thread. COM must be initialised.
std::wstring AppName(const std::wstring& id);

}  // namespace mixbar::media
