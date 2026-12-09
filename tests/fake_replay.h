// A replay buffer that records nothing: it has what a test or a picture puts into it, and writes down what it is
// asked to do.
#pragma once

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "features/replay.h"

class FakeReplay : public mixbar::Replay {
public:
    using Kind = mixbar::audio::CaptureState::Kind;

    explicit FakeReplay(mixbar::Store& settings) : Replay(settings), settings_(settings) {}

    // ---- what it holds

    State state;
    std::shared_ptr<mixbar::audio::Ring> sound;

    // So many seconds were recorded up to now. `wave` gives the sample at so many seconds before now.
    void Hold(double seconds, const std::function<float(double ago)>& wave) {
        using namespace mixbar::audio;
        const Ticks now = mixbar::audio::Now();
        state.held = std::min(seconds, state.seconds);
        const Ticks begin = now - static_cast<Ticks>(state.held * kSecond);
        sound = std::make_shared<Ring>(state.seconds, begin);
        std::vector<Frame> frames(static_cast<size_t>(state.held * kRate));
        for (size_t i = 0; i < frames.size(); ++i) {
            const float v = wave(state.held - static_cast<double>(i) / kRate);
            frames[i] = {v, v};
        }
        sound->Append(begin, frames.data(), frames.size(), false);
    }
    // Something about the state is different.
    void Tell() {
        const auto all = watchers_;
        for (const auto& w : all)
            if (const auto call = w.lock()) (*call)();
    }
    // A file that was being saved is done, or could not be.
    void EndSave(const mixbar::SavedReplay& saved) {
        --state.saving;
        state.last = saved;
        state.last->program = std::exchange(of_, {});
        Tell();
    }

    // ---- what it was asked to do

    struct Started {
        mixbar::audio::CaptureSource source;
        std::wstring program;
        bool sameProgram = false;
        double seconds = 0;
    };
    std::vector<Started> starts;
    int stops = 0, saves = 0, leftoversSaved = 0, leftoversDropped = 0;

    // ---- Replay

    void Start(const mixbar::audio::CaptureSource& source, const std::wstring& program, bool sameProgram) override {
        const double seconds = mixbar::ReplaySeconds(settings_);
        starts.push_back({source, program, sameProgram, seconds});
        if (!state.running || !(sameProgram || source == state.source)) {
            Leave();
            state.held = 0;
            sound.reset();
        }
        state.running = true;
        state.waiting = false;
        state.seconds = seconds;
        state.held = std::min(state.held, seconds);
        state.source = source;
        state.program = program;
        state.capture = {};
        state.capture.kind = Kind::Recording;
        Tell();
    }
    void Wait(const std::wstring& program) override {
        Leave();
        Reset();
        state.waiting = true;
        state.seconds = mixbar::ReplaySeconds(settings_);
        state.program = program;
        Tell();
    }
    void Stop() override {
        ++stops;
        Reset();
        state.leftover.reset();
        Tell();
    }
    void Save(std::function<void(const mixbar::SavedReplay&)>) override {
        ++saves;
        ++state.saving;
        of_ = state.program;
        Tell();
    }
    void SaveLeftover() override {
        ++leftoversSaved;
        ++state.saving;
        of_ = state.leftover->program;
        state.leftover.reset();
        Tell();
    }
    void DropLeftover() override {
        ++leftoversDropped;
        state.leftover.reset();
        Tell();
    }
    State Now() const override { return state; }
    std::unique_ptr<mixbar::audio::Subscription> Subscribe(std::function<void()> changed) override {
        struct Watch : mixbar::audio::Subscription {
            std::shared_ptr<std::function<void()>> call;
        };
        auto watch = std::make_unique<Watch>();
        watch->call = std::make_shared<std::function<void()>>(std::move(changed));
        watchers_.push_back(watch->call);
        return watch;
    }
    std::shared_ptr<const mixbar::audio::Ring> Sound() const override { return sound; }

private:
    void Leave() {
        if (!sound || state.held < 1) return;
        std::vector<mixbar::audio::Column> columns(64);
        sound->Envelope(mixbar::audio::Now(), state.seconds, columns.data(), columns.size());
        const bool silent = std::ranges::all_of(columns, [](const auto& c) { return c == mixbar::audio::Column{}; });
        if (!silent) state.leftover = {state.program, state.held};
    }
    void Reset() {
        sound.reset();
        state.running = state.waiting = false;
        state.held = 0;
        state.capture = {};
        state.source = {};
    }

    mixbar::Store& settings_;
    std::wstring of_;  // whose sound is being saved
    std::vector<std::weak_ptr<std::function<void()>>> watchers_;
};
