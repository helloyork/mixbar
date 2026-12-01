#include "app/actions.h"

#include "core/log.h"

namespace mixbar {

namespace {

const wchar_t* Name(Action a) {
    switch (a) {
    case Action::SwitchOutput: return L"SwitchOutput";
    case Action::PlayPause: return L"PlayPause";
    case Action::Solo: return L"Solo";
    case Action::MuteForeground: return L"MuteForeground";
    case Action::MicMute: return L"MicMute";
    case Action::SaveReplay: return L"SaveReplay";
    case Action::WhoWasThat: return L"WhoWasThat";
    case Action::HideWidgets: return L"HideWidgets";
    }
    return L"?";
}

}  // namespace

std::vector<Sector> DefaultSectors() {
    // Clockwise from the top. Glyphs are Segoe Fluent Icons code points.
    return {
        {Action::SwitchOutput, {L"输出设备", 0xE7F5}},   // Speakers
        {Action::PlayPause, {L"播放暂停", 0xE768}},      // Play
        {Action::Solo, {L"Solo", 0xE7F6}},               // Headphone
        {Action::MuteForeground, {L"静音当前", 0xE74F}},  // Mute
        {Action::HideWidgets, {L"隐藏挂件", 0xED1A}},     // Hide
        {Action::SaveReplay, {L"存下回放", 0xE7C8}},      // Record
        {Action::MicMute, {L"麦克风", 0xE720}},           // Microphone
        {Action::WhoWasThat, {L"刚才是谁", 0xE81C}},      // History
    };
}

std::vector<wheel::Item> ItemsOf(const std::vector<Sector>& sectors) {
    std::vector<wheel::Item> items;
    items.reserve(sectors.size());
    for (const Sector& s : sectors) items.push_back(s.item);
    return items;
}

void RunAction(Action action, HWND foreground) {
    // None of the actions exist yet; the skeleton only proves the path from the wheel to here.
    Log(L"action %ls for %ls: not implemented yet", Name(action), DescribeWindow(foreground).c_str());
}

}  // namespace mixbar
