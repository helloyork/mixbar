// The part of sessions.h that only thinks: no Windows calls.
#include <algorithm>

#include "audio/sessions.h"
#include "core/tr.h"

namespace mixbar::audio {

DWORD ProcessOf(const Listing& list, const std::wstring& program, DWORD exited) {
    DWORD any = 0;
    for (const Session& s : list.sessions) {
        if (s.program != program || !s.owner || s.owner == exited) continue;
        if (s.active) return s.owner;
        if (!any) any = s.owner;
    }
    return any;
}

void RetellNames(std::vector<Session>& sessions) {
    for (Session& s : sessions) {
        if (s.system) s.name = Tr(Str::SystemSounds);
        else if (s.ownerPath.empty()) s.name = Tr(Str::ProcessNumber, s.owner);
    }
}

std::vector<Program> GroupByProgram(const std::vector<Session>& sessions) {
    std::vector<Program> programs;
    for (size_t i = 0; i < sessions.size(); ++i) {
        const Session& s = sessions[i];
        auto it = std::find_if(programs.begin(), programs.end(), [&](const Program& p) { return p.key == s.program; });
        if (it == programs.end()) {
            Program p;
            p.key = s.program;
            p.name = s.name;
            p.path = s.ownerPath;
            p.pid = s.owner;
            p.system = s.system;
            p.muted = true;  // until a session says otherwise
            programs.push_back(std::move(p));
            it = programs.end() - 1;
        }
        it->sessions.push_back(i);
        it->active |= s.active;
        it->muted &= s.muted;
        it->volume = std::max(it->volume, s.volume);
        it->peak = std::max(it->peak, s.peak);
    }
    std::stable_partition(programs.begin(), programs.end(), [](const Program& p) { return !p.system; });
    return programs;
}

std::vector<size_t> SessionsOf(const Target& target, const std::vector<Session>& sessions) {
    std::vector<size_t> own, helpers;
    if (!target) return own;
    for (size_t i = 0; i < sessions.size(); ++i) {
        const Session& s = sessions[i];
        if (s.system) continue;
        // By executable and not only by process: browsers play from a helper of their own.
        if (s.pid == target.pid || SamePath(s.path, target.path)) own.push_back(i);
        else if (BelongsTo(target, s)) helpers.push_back(i);
    }
    return own.empty() ? helpers : own;
}

bool BelongsTo(const Target& target, const Session& s) {
    if (!target || s.system) return false;
    return s.pid == target.pid || SamePath(s.path, target.path) ||
           std::find(s.helperOf.begin(), s.helperOf.end(), target.pid) != s.helperOf.end();
}

}  // namespace mixbar::audio
