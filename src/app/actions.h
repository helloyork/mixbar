// Which action each sector of the wheel points at.
#pragma once

#include <string>
#include <vector>

#include "features/feature.h"

namespace mixbar {

// The ids of the wheel's sectors, clockwise from the top: settings.json's "wheel.sectors" if it
// lists any, else the default wheel. Eight at most.
std::vector<std::wstring> SectorIds(const Store& settings);

// The sectors as the wheel shows them. An id with no action behind it keeps its place,
// so that the other sectors stay where the hand expects them.
std::vector<wheel::Item> DescribeSectors(const std::vector<std::wstring>& ids, const Actions& actions, HWND foreground);

}  // namespace mixbar
