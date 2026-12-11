#include "app/actions.h"

#include "core/tr.h"
#include "features/solo.h"

namespace mixbar {

namespace {

constexpr size_t kMaxSectors = 8;

struct Plain {
    const wchar_t* id;
    Str label;  // shown until the action is asked, which is when the wheel opens
    wchar_t glyph = 0;
    const wchar_t* iconText = L"";

    wheel::Item Item() const { return {.label = Tr(label), .glyph = glyph, .iconText = iconText}; }
};

// Clockwise from the top: the most used controls, one diagnostic entry, and the way to the overlay
// and to getting the widgets out of sight. Glyphs are Segoe Fluent Icons code points that the Segoe MDL2 Assets of
// Windows 10 has as well. The one that comes with Windows 11 is newer and says nothing about that.
const Plain kDefaults[] = {
    {L"output", Str::OutputDevice, 0xE7F5},        // Speakers
    {L"media.play_pause", Str::PlayPause, 0xE768},  // Play
    {L"solo", Str::Solo, 0, kSoloIcon},
    {L"mute.foreground", Str::MuteApp, 0xE74F},  // Mute
    {L"widgets", Str::HideWidgets, 0xE77A},      // Unpin
    {L"replay.save", Str::SaveReplay, 0xE7C8},   // Record
    {L"overlay", Str::Overlay, 0xE8A9},          // ViewAll
    {L"who", Str::SoundHistory, 0xE81C},         // History
};

// Those that are only there when settings.json asks for them.
const Plain kOthers[] = {
    {L"media.previous", Str::Previous, 0xE892},  // Previous
    {L"media.next", Str::Next, 0xE893},          // Next
};

}  // namespace

std::vector<std::wstring> SectorIds(const Store& settings) {
    std::vector<std::wstring> ids;
    for (const json::Value& v : settings.Root()[L"wheel"][L"sectors"].Items())
        if (const std::wstring id = v.AsString(); !id.empty() && ids.size() < kMaxSectors) ids.push_back(id);
    if (ids.empty())
        for (const Plain& d : kDefaults) ids.push_back(d.id);
    return ids;
}

std::vector<wheel::Item> DescribeSectors(const std::vector<std::wstring>& ids, const Actions& actions, HWND foreground) {
    std::vector<wheel::Item> items;
    for (const std::wstring& id : ids) {
        if (SectorAction* a = actions.Find(id)) {
            items.push_back(a->Describe(foreground));
            continue;
        }
        wheel::Item item{id, 0xE9CE};  // Unknown
        for (const Plain& d : kDefaults)
            if (id == d.id) item = d.Item();
        for (const Plain& o : kOthers)
            if (id == o.id) item = o.Item();
        items.push_back(std::move(item));
    }
    return items;
}

}  // namespace mixbar
