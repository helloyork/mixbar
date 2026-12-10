// Task Scheduler made up: one task, which can be told to fail. Nothing here registers or runs a real task.
#pragma once

#include <optional>

#include "core/logon_task.h"

namespace fake {

class Scheduler : public mixbar::logon_task::Scheduler {
public:
    std::optional<mixbar::logon_task::Definition> task;
    HRESULT failRegister = S_OK, failRemove = S_OK, failRun = S_OK;
    int registered = 0, runs = 0;

    std::optional<mixbar::logon_task::Found> Read() override {
        if (!task) return std::nullopt;
        // Through the XML, as Task Scheduler gives it back.
        return mixbar::logon_task::Parse(mixbar::logon_task::Xml(*task));
    }
    HRESULT Register(const mixbar::logon_task::Definition& d) override {
        if (FAILED(failRegister)) return failRegister;
        ++registered;
        task = d;
        return S_OK;
    }
    HRESULT Remove() override {
        if (FAILED(failRemove)) return failRemove;
        task.reset();
        return S_OK;
    }
    HRESULT Run() override {
        ++runs;
        return failRun;
    }
};

}  // namespace fake
