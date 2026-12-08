#include "core/reach.h"

#include <algorithm>
#include <atomic>

#include "core/log.h"

namespace mixbar {

namespace {

constexpr wchar_t kTestPlayers[] = L"Mixbar.Test.";

std::atomic<Reach> g_reach = Reach::Everything;

bool Refuse(const std::wstring& what) {
    Log(L"refused to change %ls: this Mixbar runs for a check", what.c_str());
    return false;
}

}  // namespace

Reach ReachFor(const std::vector<std::wstring>& args) {
    const auto has = [&](const wchar_t* name) { return std::find(args.begin(), args.end(), name) != args.end(); };
    return args.empty() || (has(L"--change-sound") && !has(L"--sessions-under")) ? Reach::Everything : Reach::OwnOnly;
}

void SetReach(Reach reach) { g_reach = reach; }
Reach CurrentReach() { return g_reach; }

bool MayChangeOutput(const wchar_t* what) { return g_reach == Reach::Everything || Refuse(what); }

bool MayChangeProgram(const std::wstring& name, bool limited) {
    return g_reach == Reach::Everything || limited || Refuse(L"the sound of " + name);
}

bool MayCommandPlayer(const std::wstring& id) {
    return g_reach == Reach::Everything || id.starts_with(kTestPlayers) || Refuse(L"what " + id + L" plays");
}

}  // namespace mixbar
