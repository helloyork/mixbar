// A record of who was heard that a test or a picture has written. Times are in seconds before now.
#pragma once

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "features/panels/listening.h"

class FakeListening : public mixbar::Listening {
public:
    struct Heard {
        double from = 0, to = 0;  // 0 for one that is still going on
        float loudest = 0.1f;
    };

    explicit FakeListening(std::shared_ptr<mixbar::audio::Sessions> sessions, double recordedSeconds = 3600)
        : Listening(std::move(sessions)) {
        heard.now = 5'000'000;
        heard.recordingSince = heard.now - recordedSeconds * 1000;
    }

    mixbar::audio::ActivitySnapshot heard;
    bool shared = false, anyOutput = true;
    int recording = 0, watchingOutputs = 0;

    // Adds a program. `loudness` is how loud it is now, and `since` for how long it has been sounding, if it is.
    void Add(const std::wstring& program, std::vector<Heard> sounds, float loudness = 0, double since = 0, bool system = false,
             const std::wstring& name = {}) {
        using namespace mixbar::audio;
        ProgramActivity p;
        p.source = std::make_shared<Source>(Source{program, name.empty() ? program : name, system ? L"" : program, system});
        for (const Heard& s : sounds) {
            const double to = heard.now - s.to * 1000;
            if (to < heard.recordingSince) continue;
            p.sounds.push_back({std::max(heard.now - s.from * 1000, heard.recordingSince), to, s.loudest, s.to == 0});
        }
        if (p.sounds.empty()) return;
        p.sounding = loudness > 0;
        p.loudness = loudness;
        p.since = std::max(heard.now - since * 1000, heard.recordingSince);
        p.steady = p.sounding && heard.now - p.since >= ActivityRules().steady;
        heard.programs.push_back(std::move(p));
        // In the orders ActivitySnapshot has them in.
        std::ranges::stable_sort(heard.programs, std::greater<>(), [](const ProgramActivity& a) { return a.sounds.back().from; });
        heard.loudest.clear();
        for (size_t i = 0; i < heard.programs.size(); ++i)
            if (heard.programs[i].sounding) heard.loudest.push_back(i);
        std::ranges::stable_sort(heard.loudest, std::greater<>(), [&](size_t i) { return heard.programs[i].loudness; });
    }
    void Forget() {
        heard.programs.clear();
        heard.loudest.clear();
    }
    // Something was heard.
    void Tell() {
        if (changed_) changed_();
    }
    void SetOutput(bool any) {
        anyOutput = any;
        if (outputsChanged_) outputsChanged_(any);
    }

    // ---- Listening

    std::unique_ptr<mixbar::audio::Subscription> Record(std::function<void()> changed) override {
        changed_ = std::move(changed);
        return std::make_unique<Counted>(recording);
    }
    bool Recording() const override { return recording > 0; }
    mixbar::audio::ActivitySnapshot Look() const override { return heard; }
    bool Shared() const override { return shared; }
    std::unique_ptr<mixbar::audio::Subscription> WatchOutputs(std::function<void(bool)> changed) override {
        outputsChanged_ = changed;
        changed(anyOutput);
        return std::make_unique<Counted>(watchingOutputs);
    }
    // It is 14:26:41 on the 7th of December.
    mixbar::ClockTimes Clock(double msAgo) const override {
        constexpr int kDay = 86400, kNow = 14 * 3600 + 26 * 60 + 41;
        const auto at = [](int seconds) {
            const int day = seconds < 0 ? (seconds - kDay + 1) / kDay : 0, s = seconds - day * kDay;
            return SYSTEMTIME{2026, 12, 1, static_cast<WORD>(7 + day), static_cast<WORD>(s / 3600), static_cast<WORD>(s / 60 % 60),
                              static_cast<WORD>(s % 60), 0};
        };
        return {at(kNow), at(static_cast<int>(std::floor(kNow - msAgo / 1000)))};
    }

private:
    struct Counted : mixbar::audio::Subscription {
        explicit Counted(int& n) : count(n) { ++count; }
        ~Counted() override { --count; }
        int& count;
    };
    std::function<void()> changed_;
    std::function<void(bool)> outputsChanged_;
};
