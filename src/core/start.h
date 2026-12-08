// What Start knows about a program: the name and the picture people know it by.
//
// For programs that came as a package (from the Store, or with Windows) that is the only place to ask. Their
// executables mostly have no icon, and a description nobody has ever seen: Windows 11's Media Player calls
// itself "Microsoft.Media.Player" there, and Groove "Music Application".
//
// All of this reads files and asks the shell, so not for the UI thread. COM need not be initialised.
#pragma once

#include <windows.h>

#include <string>

namespace mixbar::start {

// The package an executable lies in, by its full name; empty when it did not come as a package.
std::wstring PackageOf(const std::wstring& path);

// The id under which Start lists the program in this file. Empty when it did not come as a package, or in one
// with several programs, where the file alone does not say which it is.
std::wstring IdOf(const std::wstring& path);

// What Start calls the program with this application user model id; empty when it has none by that id.
std::wstring NameOf(const std::wstring& id);

// Its picture there, `size` pixels square: 32 bits, the colours not multiplied by the alpha, as in an icon. The
// caller's to delete. Null when there is none.
HBITMAP PictureOf(const std::wstring& id, int size);

}  // namespace mixbar::start
