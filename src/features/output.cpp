#include "features/output.h"

#include <algorithm>
#include <mutex>

#include "audio/background.h"
#include "core/log.h"
#include "core/ui_thread.h"

namespace mixbar {

using audio::OutputDevice;
using audio::OutputList;

namespace {

constexpr wchar_t kSpeakers = 0xE7F5;

const OutputDevice* Find(const OutputList& list, const std::wstring& id) {
    for (const OutputDevice& d : list)
        if (d.id == id) return &d;
    return nullptr;
}

const OutputDevice* Current(const OutputList& list) {
    for (const OutputDevice& d : list)
        if (d.IsDefault()) return &d;
    return nullptr;
}

// The device `steps` places after `from` in the list (before it, when negative), around the ends. `from`
// need not be in the list any more: then the places are counted from where it would be. Null is a place
// before the first.
const OutputDevice& Move(const OutputList& list, const OutputDevice* from, int steps) {
    const int count = static_cast<int>(list.size());
    const auto at = from ? std::lower_bound(list.begin(), list.end(), *from, audio::ComesBefore) : list.begin();
    const bool there = from && at != list.end() && at->id == from->id;
    const int place = static_cast<int>(at - list.begin()) + steps - (!there && steps > 0 ? 1 : 0);
    return list[((place % count) + count) % count];
}

std::vector<std::wstring> SkipList(const Store& settings) {
    std::vector<std::wstring> ids;
    for (const json::Value& v : settings.Root()[L"output"][L"skip"].Items()) ids.push_back(v.AsString());
    return ids;
}

}  // namespace

bool OutputChoice::Skipped(const std::wstring& id) const {
    return std::find(skip_.begin(), skip_.end(), id) != skip_.end();
}

OutputList OutputChoice::Rotation() const {
    OutputList list;
    for (const OutputDevice& d : devices_)
        if (d.IsDefault() || !Skipped(d.id)) list.push_back(d);
    return list;
}

void OutputChoice::SetDevices(OutputList devices) {
    devices_ = std::move(devices);
    known_ = true;
    if (pick_) {
        // Keep up with a new name or a change of default, but hold on to a pick that has gone.
        if (const OutputDevice* d = Find(devices_, pick_->id)) pick_ = *d;
    }
    if (const int steps = std::exchange(waiting_, 0)) Scroll(steps);
}

void OutputChoice::Scroll(int steps) {
    if (!steps) return;
    scrolled_ = true;
    if (!known_) {
        waiting_ += steps;
        return;
    }
    const OutputList list = Rotation();
    if (list.empty() || (list.size() == 1 && !pick_ && list[0].IsDefault())) return;  // nowhere to go
    const OutputDevice* from = pick_ ? &*pick_ : Current(list);
    pick_ = OutputDevice(Move(list, from, -steps));
}

bool OutputChoice::Center(wheel::Center* center) const {
    if (!scrolled_) return false;
    *center = {};
    if (!known_) return true;
    const OutputList list = Rotation();
    if (!pick_) {
        *center = {L"—", devices_.empty() ? L"没有输出设备" : L"没有其他设备"};
        return true;
    }
    const OutputDevice* d = Find(devices_, pick_->id);
    if (!d) {
        *center = {L"—", L"设备已断开"};
        return true;
    }
    const auto place = std::find_if(list.begin(), list.end(), [&](const OutputDevice& o) { return o.id == d->id; });
    // A skipped device can only be picked while it is the default. If it stops being that, it has no place.
    if (place != list.end()) center->value = Fmt(L"%d/%d", static_cast<int>(place - list.begin()) + 1, static_cast<int>(list.size()));
    center->caption = audio::ShortName(*d, devices_);
    return true;
}

OutputChoice::Decision OutputChoice::Release() const {
    using Kind = Decision::Kind;
    if (pick_) {
        const OutputDevice* d = Find(devices_, pick_->id);
        if (!d) return {Kind::Gone, *pick_};
        return {d->roles == audio::kAllRoles ? Kind::Already : Kind::Switch, *d};
    }
    if (devices_.empty()) return {Kind::NoDevices, {}};
    const OutputList list = Rotation();
    const OutputDevice* current = Current(list);
    if (list.empty()) return {Kind::AllSkipped, devices_.front()};
    if (current && list.size() == 1) return {devices_.size() == 1 ? Kind::OnlyOne : Kind::AllSkipped, *current};
    return {Kind::Switch, Move(list, current, 1)};
}

ui::Notice OutputNotice(const OutputChoice::Decision& decision, const audio::SwitchResult& result) {
    using Kind = OutputChoice::Decision::Kind;
    ui::Notice n;
    n.title = audio::FullName(decision.device);
    n.glyph = audio::Glyph(decision.device.form);
    n.tone = ui::Notice::Tone::Quiet;
    switch (decision.kind) {
    case Kind::Switch:
        if (result.Ok()) {
            n.text = L"已设为输出设备";
            n.tone = ui::Notice::Tone::Plain;
        } else if ((result.roles & (audio::kConsole | audio::kMultimedia)) == (audio::kConsole | audio::kMultimedia)) {
            n.text = L"已设为输出设备，但通话声音仍用原来的设备";
            n.tone = ui::Notice::Tone::Plain;
        } else {
            n.text = L"未能设为输出设备";
        }
        break;
    case Kind::NoDevices:
        n.title = L"输出设备";
        n.glyph = kSpeakers;
        n.text = L"没有可用的输出设备";
        break;
    case Kind::OnlyOne: n.text = L"没有其他输出设备可以切换"; break;
    case Kind::AllSkipped: n.text = L"其他输出设备都已设为跳过"; break;
    case Kind::Already: n.text = L"已经是当前输出设备"; break;
    case Kind::Gone: n.text = L"设备已断开，没有切换"; break;
    }
    return n;
}

namespace {

class SwitchOutput : public SectorAction {
public:
    explicit SwitchOutput(Services& services) : services_(services) {}

    wheel::Item Describe(HWND) override { return {L"输出设备", kSpeakers}; }

    // The devices are only looked up once there is scrolling, and then followed until the sector is left.
    // The first notch does not wait for them: the candidate appears when they are there.
    bool Scroll(int steps, wheel::Center* center) override {
        if (steps && !watch_) {
            choice_ = OutputChoice(SkipList(services_.settings));
            watch_ = std::make_unique<audio::OutputWatch>([this](const OutputList& devices) {
                choice_.SetDevices(devices);
                services_.sectorsChanged();
            });
        }
        choice_.Scroll(steps);
        return choice_.Center(center);
    }

    void Dismiss() override {
        watch_.reset();
        choice_ = OutputChoice();
    }

    void Run(HWND foreground) override {
        OutputChoice choice = watch_ ? choice_ : OutputChoice(SkipList(services_.settings));
        Dismiss();
        audio::RunInBackground([choice = std::move(choice), foreground, turn = turn_, notices = &services_.notices]() mutable {
            // One after the other: a second release has to find the device the first one switched to.
            std::lock_guard<std::mutex> hold(*turn);
            choice.SetDevices(audio::ListOutputs());
            const OutputChoice::Decision decision = choice.Release();
            audio::SwitchResult result;
            if (decision.kind == OutputChoice::Decision::Kind::Switch) {
                result = audio::SetDefaultOutput(decision.device.id);
                Log(L"output: switching to %ls %ls: default for roles %u, 0x%08X", audio::FullName(decision.device).c_str(),
                    decision.device.id.c_str(), result.roles, static_cast<unsigned>(result.error));
            }
            ui::Notice notice = OutputNotice(decision, result);
            notice.window = foreground;
            ui_thread::Post([notices, notice = std::move(notice)] { notices->Show(notice); });
        });
    }

private:
    Services& services_;
    OutputChoice choice_;
    std::unique_ptr<audio::OutputWatch> watch_;
    std::shared_ptr<std::mutex> turn_ = std::make_shared<std::mutex>();
};

}  // namespace

void RegisterOutput(Services& services, Actions& actions) {
    actions.Add(L"output", std::make_unique<SwitchOutput>(services));
}

}  // namespace mixbar
