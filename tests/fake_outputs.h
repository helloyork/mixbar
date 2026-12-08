// Playback devices made up for a test. Switching takes as long as the test says: until Finish.
#pragma once

#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "features/output.h"

class FakeOutputs : public mixbar::OutputSystem {
public:
    using List_ = mixbar::audio::OutputList;

    List_ devices;
    std::vector<std::wstring> switchedTo;
    bool refuse = false;  // the system says no
    bool wait = false;    // keep work back until Finish

    // The devices in their order, with `current` as the default for everything, or for everything but calls.
    void Set(List_ list, const std::wstring& current, const std::wstring& calls = {}) {
        devices = std::move(list);
        std::sort(devices.begin(), devices.end(), mixbar::audio::ComesBefore);
        MakeCurrent(current, calls.empty() ? current : calls);
        Tell();
    }
    void Tell() {
        std::erase_if(watchers_, [](const auto& w) { return w.expired(); });
        const auto all = watchers_;
        for (const auto& weak : all)
            if (const auto w = weak.lock()) (*w)(devices);
    }
    void Finish() {
        std::vector<std::function<void()>> work;
        work.swap(work_);
        for (const auto& w : work) w();
    }
    size_t Watchers() const {
        return std::count_if(watchers_.begin(), watchers_.end(), [](const auto& w) { return !w.expired(); });
    }

    std::shared_ptr<void> Watch(std::function<void(const List_&)> changed) override {
        auto watcher = std::make_shared<std::function<void(const List_&)>>(std::move(changed));
        watchers_.push_back(watcher);
        return watcher;  // the first list comes with the next Tell, as it comes later in the real one
    }
    List_ List() override { return devices; }
    mixbar::audio::SwitchResult MakeDefault(const std::wstring& id) override {
        switchedTo.push_back(id);
        if (refuse) return {0, E_FAIL};
        MakeCurrent(id, id);
        return {mixbar::audio::kAllRoles, S_OK};
    }
    void Run(std::function<void()> work) override {
        if (wait) work_.push_back(std::move(work));
        else work();
    }

private:
    void MakeCurrent(const std::wstring& id, const std::wstring& calls) {
        using namespace mixbar::audio;
        for (OutputDevice& d : devices)
            d.roles = (d.id == id ? kConsole | kMultimedia : 0u) | (d.id == calls ? kCommunications : 0u);
    }

    std::vector<std::weak_ptr<std::function<void(const List_&)>>> watchers_;
    std::vector<std::function<void()>> work_;
};
