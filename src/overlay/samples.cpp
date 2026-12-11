#include "overlay/samples.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <thread>

#include "core/language.h"
#include "core/log.h"
#include "core/tr.h"
#include "core/ui_thread.h"
#include "ui/controls.h"
#include "ui/layout.h"
#include "ui/scroll.h"

namespace mixbar {

namespace {

using namespace ui;

// ---- settings

class SettingsSample : public Panel {
public:
    explicit SettingsSample(Services& services)
        : Panel(services, {.id = L"sample.settings",
                           .title = Str::SampleSettings,
                           .glyph = 0xE713,  // Settings
                           .intent = Intent::Control,
                           .size = {340, 220},
                           .least = {260, 180}}) {}

    std::unique_ptr<View> CreateView() override {
        auto content = std::make_unique<Column>(14.0f);
        content->SetPadding({theme::kPadding, 0, theme::kPadding, theme::kPadding});

        auto& style = content->Add<Segmented>(std::vector<Choice>{{Sample(L"Waveform", L"波形")}, {Sample(L"Spectrum", L"频谱")}, {Sample(L"Level", L"电平")}}, Settings()[L"style"].AsInt(0));
        style.onSelect = [this](int selected) {
            Settings().Set(L"style", selected);
            SaveSettings();
        };

        auto& level = content->Add<Row>(12.0f);
        level.Add<Label>(Sample(L"Sensitivity", L"灵敏度"));
        auto& slider = level.Add<Slider>(Sensitivity());
        slider.SetGrow(1);
        percent_ = &level.Add<Label>(L"", TextStyle::Caption);
        percent_->SetWidth(34);
        percent_->SetTextAlign(TextAlign::Far);
        slider.onChange = [this](float value) {
            Settings().Set(L"sensitivity", std::round(value * 1000) / 1000.0);
            Refresh();
        };
        slider.onCommit = [this](float) { SaveSettings(); };

        auto& mirror = content->Add<Row>(12.0f);
        mirror.Add<Label>(Sample(L"Mirror left and right", L"左右镜像")).SetGrow(1);
        mirror.Add<Toggle>(Settings()[L"mirror"].AsBool()).onChange = [this](bool on) {
            Settings().Set(L"mirror", on);
            SaveSettings();
        };
        return content;
    }
    void DestroyView() override { percent_ = nullptr; }
    void Refresh() override { percent_->SetText(Fmt(L"%d%%", static_cast<int>(std::lround(Sensitivity() * 100)))); }

private:
    float Sensitivity() { return static_cast<float>(Settings()[L"sensitivity"].AsNumber(0.5)); }

    Label* percent_ = nullptr;
};

// ---- a list that does not stand still

struct Source {
    std::wstring name;
    float level = 0;
};

class SourceRow : public ListRow {
public:
    SourceRow() : ListRow(12) {
        SetPadding({12, 6, 12, 6});
        name_ = &Add<Label>();
        name_->SetGrow(1);
        level_ = &Add<LevelSlider>(1.0f);
        level_->SetWidth(120);
    }
    void Bind(const Source& s, bool loudest) {
        name_->SetText(s.name);
        level_->SetLevel(s.level);
        SetCurrent(loudest);
    }

private:
    Label* name_;
    LevelSlider* level_;
};

class LevelsSample : public Panel {
public:
    explicit LevelsSample(Services& services)
        : Panel(services, {.id = L"sample.levels",
                           .title = Str::SampleList,
                           .glyph = 0xE9D9,  // Diagnostic
                           .intent = Intent::Diagnose,
                           .size = {360, 320},
                           .least = {260, 140},
                           .refresh = 0.1f}) {}

    std::unique_ptr<View> CreateView() override {
        auto list = std::make_unique<List>();
        list->Content().SetPadding({8, 0, 8, 8});
        list->Content().SetGap(2);
        list_ = list.get();
        return list;
    }
    void DestroyView() override { list_ = nullptr; }

    void Refresh() override {
        // The loudest first. The levels are made up, and the same in every run.
        ++step_;
        const wchar_t* const names[] = {Sample(L"Browser", L"浏览器"),
                                        Sample(L"Music player", L"音乐播放器"),
                                        Sample(L"A game with a very long name: Ultimate Deluxe Edition of the Year", L"名字很长的一个游戏：终极豪华年度完整版"),
                                        Sample(L"Chat", L"聊天"),
                                        Tr(Str::SystemSounds).c_str(),
                                        Sample(L"Meeting", L"会议"),
                                        Sample(L"Video editor", L"视频剪辑")};
        std::vector<Source> sources;
        for (int i = 0; i < 7; ++i) {
            const float swing = std::sin(step_ * (0.021f + 0.004f * i) + 1.7f * i);
            sources.push_back({names[i], std::max(0.0f, swing) * (0.35f + 0.1f * (i % 3))});
        }
        std::stable_sort(sources.begin(), sources.end(), [](const Source& a, const Source& b) { return a.level > b.level; });
        // By name, so that a row stays the same object wherever the order takes it.
        list_->Sync<SourceRow>(sources, [](const Source& s) { return s.name; },
                               [&](SourceRow& row, const Source& s) { row.Bind(s, s.name == sources.front().name); });
    }

private:
    List* list_ = nullptr;
    int step_ = 0;
};

// ---- something that runs

// Counts ten times a second on a thread of its own, as a recording would run on one.
class Counter {
public:
    explicit Counter(std::function<void()> counted) : counted_(std::move(counted)), thread_([this] { Run(); }) {}
    ~Counter() {
        {
            std::lock_guard<std::mutex> hold(lock_);
            end_ = true;
        }
        wake_.notify_one();
        thread_.join();
    }
    int Count() const { return count_; }

private:
    void Run() {
        std::unique_lock<std::mutex> hold(lock_);
        while (!wake_.wait_for(hold, std::chrono::milliseconds(100), [this] { return end_; })) {
            ++count_;
            counted_();
        }
    }

    const std::function<void()> counted_;
    std::atomic<int> count_ = 0;
    std::mutex lock_;
    std::condition_variable wake_;
    bool end_ = false;
    std::thread thread_;  // last, so that everything it uses is there first
};

class RecorderSample : public Panel {
public:
    explicit RecorderSample(Services& services)
        : Panel(services, {.id = L"sample.recorder",
                           .title = Str::SampleRecording,
                           .glyph = 0xE7C8,  // Record
                           .intent = Intent::Capture,
                           .size = {300, 150},
                           .least = {220, 130}}) {}

    void Start() override {
        // The thread only says that there is news. It can still be on its way to the UI thread when the panel is
        // stopped, so it brings something along that tells whether this run goes on.
        running_ = std::make_shared<int>();
        counter_ = std::make_unique<Counter>([this, running = std::weak_ptr<int>(running_)] {
            ui_thread::Post([this, running] {
                if (!running.expired() && value_) Refresh();
            });
        });
    }
    void Stop() override {
        Log(L"sample.recorder counted to %d", counter_->Count());
        running_.reset();
        counter_.reset();
    }

    std::unique_ptr<View> CreateView() override {
        auto content = std::make_unique<Column>(4.0f);
        content->SetPadding({theme::kPadding, 0, theme::kPadding, theme::kPadding});
        value_ = &content->Add<Label>(L"", TextStyle::Value);
        return content;
    }
    void DestroyView() override { value_ = nullptr; }
    void Refresh() override { value_->SetText(Tr(Str::Seconds, Fmt(L"%.1f", counter_->Count() / 10.0))); }

private:
    std::shared_ptr<int> running_;
    std::unique_ptr<Counter> counter_;
    Label* value_ = nullptr;
};

}  // namespace

void RegisterSamplePanels(Services& services, Panels& panels) {
    panels.Add(std::make_unique<SettingsSample>(services));
    panels.Add(std::make_unique<LevelsSample>(services));
    panels.Add(std::make_unique<RecorderSample>(services));
}

}  // namespace mixbar
