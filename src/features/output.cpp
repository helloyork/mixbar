#include "features/output.h"

#include <algorithm>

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

// 「3- Gaming Headset」 and 「2 - UHD Monitor」 without the number.
std::wstring WithoutNumber(const std::wstring& s) {
    size_t i = 0;
    while (i < s.size() && s[i] >= L'0' && s[i] <= L'9') ++i;
    if (i == 0) return s;
    if (i < s.size() && s[i] == L' ') ++i;
    return i + 2 < s.size() && s[i] == L'-' && s[i + 1] == L' ' ? s.substr(i + 2) : s;
}

// The label with more and more in it: 0 is the shortest, kFullest has all there is.
constexpr int kFullest = 2;
OutputLabel Label(const OutputDevice& d, int detail) {
    const bool numbers = detail == kFullest;
    const std::wstring name = numbers ? d.name : WithoutNumber(d.name);
    const std::wstring adapter = numbers ? d.adapter : WithoutNumber(d.adapter);
    if (d.form == audio::DeviceForm::Display && !name.empty())
        return {name, detail == 0 || adapter.empty() || adapter == name ? L"显示器" : adapter};
    if (name.empty() || adapter.empty() || name == adapter) return {adapter.empty() ? name : adapter, L""};
    return {adapter, name};
}

}  // namespace

OutputLabel LabelOutput(const OutputDevice& device, const OutputList& all) {
    for (int detail = 0; detail <= kFullest; ++detail) {
        const OutputLabel label = Label(device, detail);
        if (std::none_of(all.begin(), all.end(), [&](const OutputDevice& o) {
                return o.id != device.id && Label(o, detail) == label;
            }))
            return label;
    }
    // Windows itself calls them the same. What has not helped to tell them apart is left out again.
    OutputLabel label = Label(device, kFullest);
    const auto before = std::count_if(all.begin(), all.end(), [&](const OutputDevice& o) {
        return o.id < device.id && Label(o, kFullest) == label;
    });
    if (device.form == audio::DeviceForm::Display) label.kind = L"显示器";
    if (before) label.name += Fmt(L" (%d)", static_cast<int>(before) + 1);
    return label;
}

std::wstring OutputName(const OutputDevice& device, const OutputList& all) {
    const OutputLabel label = LabelOutput(device, all);
    bool name = true, kind = !label.kind.empty();
    for (const OutputDevice& o : all) {
        if (o.id == device.id) continue;
        const OutputLabel other = LabelOutput(o, all);
        name &= other.name != label.name;
        kind &= other.kind != label.kind && other.name != label.kind;
    }
    return name ? label.name : kind ? label.kind : label.kind + L" (" + label.name + L")";
}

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

void OutputChoice::Pick(OutputDevice device) {
    scrolled_ = true;
    waiting_ = 0;
    pick_ = std::move(device);
}

bool OutputChoice::Center(wheel::Center* center) const {
    if (!scrolled_) return false;
    *center = {};
    if (!known_) return true;
    const OutputList list = Rotation();
    if (!pick_) {
        *center = {L"—", devices_.empty() ? L"无输出设备" : L"无其他设备"};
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

ui::Notice OutputNotice(const OutputChoice::Decision& decision, const audio::SwitchResult& result, const OutputList& all) {
    using Kind = OutputChoice::Decision::Kind;
    ui::Notice n;
    n.title = OutputName(decision.device, all);
    n.glyph = audio::Glyph(decision.device.form);
    n.tone = ui::Notice::Tone::Quiet;
    switch (decision.kind) {
    case Kind::Switch:
        if (result.Ok()) {
            n.tone = ui::Notice::Tone::Plain;  // the device it is now is all there is to say
        } else if ((result.roles & (audio::kConsole | audio::kMultimedia)) == (audio::kConsole | audio::kMultimedia)) {
            n.text = L"通话设备未切换";
            n.tone = ui::Notice::Tone::Plain;
        } else {
            n.text = L"切换失败";
        }
        break;
    case Kind::NoDevices:
        n.title = L"无输出设备";
        n.glyph = kSpeakers;
        break;
    case Kind::OnlyOne: n.text = L"无其他设备"; break;
    case Kind::AllSkipped: n.text = L"其他设备已排除"; break;
    case Kind::Already: n.text = L"当前设备"; break;
    case Kind::Gone: n.text = L"已断开"; break;
    }
    return n;
}

// ---- The devices, shared

namespace {

class WindowsSystem : public OutputSystem {
public:
    std::shared_ptr<void> Watch(std::function<void(const OutputList&)> changed) override {
        return std::make_shared<audio::OutputWatch>(std::move(changed));
    }
    OutputList List() override { return audio::ListOutputs(); }
    audio::SwitchResult MakeDefault(const std::wstring& id) override { return audio::SetDefaultOutput(id); }
    void Run(std::function<void()> work) override { audio::RunInBackground(std::move(work)); }
};

}  // namespace

std::shared_ptr<OutputSystem> WindowsOutputs() {
    return std::make_shared<WindowsSystem>();
}

void Outputs::Switch(OutputChoice choice, HWND window, std::function<void(unsigned roles)> done) {
    system_->Run([choice = std::move(choice), window, done = std::move(done), system = system_, turn = turn_,
                  notices = &services_.notices]() mutable {
        std::lock_guard<std::mutex> hold(*turn);
        const OutputList all = system->List();
        choice.SetDevices(all);
        const OutputChoice::Decision decision = choice.Release();
        audio::SwitchResult result;
        if (decision.kind == OutputChoice::Decision::Kind::Already) result.roles = decision.device.roles;
        if (decision.kind == OutputChoice::Decision::Kind::Switch) {
            result = system->MakeDefault(decision.device.id);
            Log(L"output: switching to %ls %ls: default for roles %u, 0x%08X", audio::FullName(decision.device).c_str(),
                decision.device.id.c_str(), result.roles, static_cast<unsigned>(result.error));
        }
        ui::Notice notice = OutputNotice(decision, result, all);
        notice.window = window;
        ui_thread::Post([notices, notice = std::move(notice), done = std::move(done), roles = result.roles] {
            notices->Show(notice);
            if (done) done(roles);
        });
    });
}

std::vector<std::wstring> Outputs::Skipped() const {
    std::vector<std::wstring> ids;
    for (const json::Value& v : services_.settings.Root()[L"output"][L"skip"].Items())
        if (std::wstring id = v.AsString(); !id.empty()) ids.push_back(std::move(id));
    return ids;
}

bool Outputs::IsSkipped(const std::wstring& id) const {
    const std::vector<std::wstring> ids = Skipped();
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

void Outputs::SetSkipped(const std::wstring& id, bool skipped) {
    if (id.empty() || IsSkipped(id) == skipped) return;
    // The others stay as they are, also those that are not plugged in at the moment.
    json::Value list = json::Value::Array();
    for (const std::wstring& other : Skipped())
        if (other != id) list.Append(other);
    if (skipped) list.Append(id);
    services_.settings.Section(L"output").Set(L"skip", std::move(list));
    services_.settings.SaveSoon();
}

// ---- The sector

namespace {

class SwitchOutput : public SectorAction {
public:
    SwitchOutput(Services& services, std::shared_ptr<Outputs> outputs)
        : services_(services), outputs_(std::move(outputs)) {}

    wheel::Item Describe(HWND) override { return {L"输出设备", kSpeakers}; }

    // The devices are only looked up once there is scrolling, and then followed until the sector is left.
    // The first notch does not wait for them: the candidate appears when they are there.
    bool Scroll(int steps, wheel::Center* center) override {
        if (steps && !watch_) {
            choice_ = OutputChoice(outputs_->Skipped());
            watch_ = outputs_->Watch([this](const OutputList& devices) {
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
        OutputChoice choice = watch_ ? choice_ : OutputChoice(outputs_->Skipped());
        Dismiss();
        outputs_->Switch(std::move(choice), foreground);
    }

private:
    Services& services_;
    const std::shared_ptr<Outputs> outputs_;
    OutputChoice choice_;
    std::shared_ptr<void> watch_;
};

}  // namespace

void RegisterOutput(Services& services, Actions& actions, std::shared_ptr<Outputs> outputs) {
    actions.Add(L"output", std::make_unique<SwitchOutput>(services, std::move(outputs)));
}

}  // namespace mixbar
