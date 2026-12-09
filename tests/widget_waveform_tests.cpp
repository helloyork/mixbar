// The waveform as a widget: whom it listens to and for how long, when there is nothing to see, what it says about
// itself, and its part of the settings card. The sound is made up; what becomes of it is in widget_wave_tests.cpp.
#include <windows.h>

#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "check.h"
#include "fake_sessions.h"
#include "ui/controls.h"
#include "ui/scroll.h"
#include "ui_stage.h"
#include "widgets/setting_lines.h"
#include "widgets/wave_miniature.h"
#include "widgets/wave_settings.h"
#include "widgets/wave_view.h"
#include "widgets/waveform.h"

using namespace mixbar;
using namespace mixbar::widgets;
using audio::CaptureSource;
using audio::CaptureState;

namespace {

constexpr audio::Ticks kStart = 1'000'000'000;

// A sound card that plays a tone, or silence, to everybody who listens.
struct Room {
    struct OneEar : Ear {
        OneEar(Room& room, const CaptureSource& source, std::function<void()> changed)
            : room(room), source(source), changed(std::move(changed)), ring(std::make_shared<audio::Ring>(2, kStart)) {
            state.kind = CaptureState::Kind::Recording;
            room.ears.push_back(this);
        }
        ~OneEar() override { std::erase(room.ears, this); }
        const CaptureState& State() const override { return state; }
        std::shared_ptr<const audio::Ring> Sound() const override { return ring; }

        Room& room;
        const CaptureSource source;
        const std::function<void()> changed;
        const std::shared_ptr<audio::Ring> ring;
        CaptureState state;
        int64_t written = 0;
    };

    std::shared_ptr<FakeSessions> sessions = std::make_shared<FakeSessions>();
    std::vector<OneEar*> ears;
    int opened = 0;
    ui::Stage stage;
    const double began = stage.time;
    bool playing = true;
    std::unique_ptr<WidgetType> type;

    Room() {
        type = MakeWaveform(sessions, {[this](const CaptureSource& source, std::function<void()> changed) -> std::unique_ptr<Ear> {
                                           ++opened;
                                           return std::make_unique<OneEar>(*this, source, std::move(changed));
                                       },
                                       [this] { return Now(); }});
    }
    audio::Ticks Now() {
        const audio::Ticks now = kStart + std::llround((stage.time - began) * audio::kSecond);
        for (OneEar* ear : ears) {
            std::vector<audio::Frame> piece(audio::kRate / 100);
            for (;;) {
                const audio::Ticks at = kStart + ear->written * audio::kSecond / audio::kRate;
                if (at + audio::kSecond / 100 > now) break;
                for (size_t i = 0; i < piece.size(); ++i) {
                    const float v = playing ? 0.3f * std::sin(static_cast<float>(ear->written + i) * 0.1f) : 0;
                    piece[i] = {v, v};
                }
                ear->ring->Append(at, piece.data(), piece.size(), false);
                ear->written += static_cast<int64_t>(piece.size());
            }
        }
        return now;
    }
    json::Value Settings(const WaveSettings& wave = {}) { return SaveWave(wave); }
    void Change(OneEar& ear, CaptureState state) {
        ear.state = state;
        const auto changed = ear.changed;
        changed();
    }
};

WaveSettings Of(const wchar_t* program) {
    WaveSettings wave;
    wave.program = program;
    wave.programName = program;
    return wave;
}

// Everything of this kind in a tree, from the top.
template <class T>
void Collect(ui::View& in, std::vector<T*>* all) {
    if (auto* t = dynamic_cast<T*>(&in)) all->push_back(t);
    for (const auto& c : in.Children()) Collect(*c, all);
}
template <class T>
std::vector<T*> All(ui::View& in) {
    std::vector<T*> all;
    Collect(in, &all);
    return all;
}

}  // namespace

TEST(WaveformListensToEverythingForAsLongAsItRuns) {
    Room room;
    auto widget = room.type->Start(room.Settings(), false);
    CHECK(room.ears.size() == 1 && room.ears[0]->source.kind == CaptureSource::Kind::DefaultOutput);
    CHECK(room.sessions->Subscribers() == 0);
    widget->Apply(room.Settings({.style = WaveStyle::Line, .smoothing = 0.9f}), true);
    CHECK(room.opened == 1);  // how it looks has nothing to do with it
    widget.reset();
    CHECK(room.ears.empty());
}

TEST(WaveformFollowsAProgramFromProcessToProcess) {
    Room room;
    auto widget = room.type->Start(room.Settings(Of(L"player")), false);
    int told = 0;
    widget->onChanged = [&] { ++told; };
    CHECK(room.ears.empty() && room.sessions->Subscribers() == 1);
    CHECK(widget->GetStatus().text == L"等待播放");
    room.sessions->Play(L"other", 5);
    room.sessions->Tell();
    CHECK(room.ears.empty());

    room.sessions->Play(L"player", 7);
    room.sessions->Tell();
    CHECK(room.ears.size() == 1 && room.ears[0]->source == (CaptureSource{CaptureSource::Kind::Program, {}, 7}));
    CHECK(room.sessions->Subscribers() == 0);  // there is nothing more to learn
    CHECK(told > 0 && widget->GetStatus().text.empty());

    // It exits. What it started is still heard, until there is another process.
    CaptureState ended = room.ears[0]->state;
    ended.ended = true;
    room.Change(*room.ears[0], ended);
    CHECK(room.ears.size() == 1 && room.sessions->Subscribers() == 1);
    CHECK(widget->GetStatus().text == L"等待播放");
    room.sessions->Tell();  // its session is still listed for a moment
    CHECK(room.opened == 1);
    room.sessions->Quit(7);
    room.sessions->Play(L"player", 9);
    room.sessions->Tell();
    CHECK(room.ears.size() == 1 && room.ears[0]->source.pid == 9 && room.sessions->Subscribers() == 0);

    // Another source, and back to everything.
    widget->Apply(room.Settings(Of(L"other")), false);
    CHECK(room.ears.empty() && room.sessions->Subscribers() == 1);
    room.sessions->Tell();
    CHECK(room.ears.size() == 1 && room.ears[0]->source.pid == 5);
    widget->Apply(room.Settings(), false);
    CHECK(room.ears.size() == 1 && room.ears[0]->source.kind == CaptureSource::Kind::DefaultOutput);
    widget->Apply(room.Settings(Of(L"nobody")), false);
    widget.reset();
    CHECK(room.ears.empty() && room.sessions->Subscribers() == 0);
}

TEST(WaveformWantsToFadeInSilenceIfItIsSetTo) {
    Room room;
    auto widget = room.type->Start(room.Settings(), false);
    int told = 0;
    widget->onChanged = [&] { ++told; };
    ui::Layer& layer = room.stage.Add({0, 0, 300, 60});
    layer.Root().Insert(0, widget->CreateView(true));
    room.stage.Run(1);
    CHECK(!widget->WantsToFade() && told == 0);
    room.playing = false;
    room.stage.Run(1.5);
    CHECK(!widget->WantsToFade());
    room.stage.Run(1);
    CHECK(widget->WantsToFade() && told == 1);
    room.stage.Run(1);
    CHECK(room.stage.Run(3) == 0);  // it cannot be seen, and nothing is drawn

    // On the overlay it is still there, and goes on until only silence is left in it.
    widget->DestroyView();
    layer.Root().RemoveAll();
    layer.Root().Insert(0, widget->CreateView(false));
    CHECK(widget->WantsToFade());  // it is as quiet as it was
    room.playing = true;
    room.stage.Run(0.5);
    CHECK(!widget->WantsToFade() && told == 2);
    room.playing = false;
    room.stage.Run(4);
    CHECK(widget->WantsToFade() && room.stage.Run(0.5) > 20);

    widget->Apply(room.Settings({.fade = false}), false);
    CHECK(!widget->WantsToFade() && told == 4);
}

// A window that has faded away has no frames. It has to come back all the same.
TEST(WaveformHearsWithoutFrames) {
    Room room;
    room.playing = false;
    auto widget = room.type->Start(room.Settings(), false);
    ui::Layer& layer = room.stage.Add({0, 0, 300, 60});
    layer.Root().Insert(0, widget->CreateView(true));
    const auto wait = [&](double seconds) {
        for (const double end = room.stage.time + seconds; room.stage.time < end;) {
            room.stage.time += 0.01;
            if (room.stage.scene.NextTimer() == 0) room.stage.scene.RunTimers();
        }
    };
    wait(3);
    CHECK(widget->WantsToFade());
    room.playing = true;
    wait(0.3);
    CHECK(!widget->WantsToFade());
}

TEST(WaveformSaysWhyThereIsNothing) {
    Room room;
    auto widget = room.type->Start(room.Settings(), false);
    CHECK(widget->GetStatus().text.empty());  // as long as all is well
    int told = 0;
    widget->onChanged = [&] { ++told; };
    const auto says = [&](CaptureState state, const std::wstring& what, const std::wstring& detail = {}) {
        room.Change(*room.ears[0], std::move(state));
        const Widget::Status now = widget->GetStatus();
        return now.text == what && now.detail == detail;
    };
    CHECK(says({.kind = CaptureState::Kind::NoDevice}, L"无输出设备"));
    CHECK(says({.kind = CaptureState::Kind::InUse}, L"输出设备被独占"));
    CHECK(says({.kind = CaptureState::Kind::Unsupported}, L"此版本 Windows 不支持单个应用"));
    CHECK(says({.kind = CaptureState::Kind::Failed, .error = E_FAIL}, L"无法获取音频", L"错误 0x80004005"));
    CHECK(says({.kind = CaptureState::Kind::Recording, .silenced = true}, L"音频采集被其他应用静音"));
    CHECK(says({.kind = CaptureState::Kind::Recording}, L""));
    CHECK(told == 6);
}

TEST(WaveformIsSetUpOnItsCard) {
    Room room;
    room.sessions->Play(L"b", 2);
    room.sessions->Play(L"a", 1);
    room.sessions->PlaySystemSounds();
    json::Value settings = room.type->Complete(json::Value::Object());
    settings.Set(L"later", 5);  // of a Mixbar to come
    json::Value last;
    bool done = false;
    int told = 0;
    ui::Layer& layer = room.stage.Add({0, 0, 320, 600});
    auto& card = layer.SetRoot<ui::Column>();
    ui::Column &look = card.Add<ui::Column>(), &features = card.Add<ui::Column>(), &hiding = card.Add<ui::Column>();
    room.type->AddControls({look, features, hiding}, settings, [&](const json::Value& now, bool complete) {
        last = now;
        done = complete;
        ++told;
    });
    room.sessions->Tell();
    room.stage.Run(0.1);
    CHECK(told == 0);
    const auto click = [&](const ui::View& v) {
        room.stage.Run(1);
        room.stage.Click(v.WindowBounds().Center());
    };

    // The three styles as they would look, in the colour and the way up that are chosen.
    const auto styles = All<ui::Tile>(look);
    const auto pictures = All<WaveMiniature>(look);
    CHECK(styles.size() == 3 && pictures.size() == 3);
    const auto marked = [&] {
        std::string marks;
        for (const ui::Tile* t : styles) marks += t->GetMark() == ui::Tile::Mark::Selected ? 'x' : '.';
        return marks;
    };
    CHECK(styles[0]->Tip() == L"线条" && pictures[0]->Shown().style == WaveStyle::Line);
    CHECK(styles[1]->Tip() == L"填充" && pictures[1]->Shown().style == WaveStyle::Filled);
    CHECK(styles[2]->Tip() == L"柱状" && pictures[2]->Shown().style == WaveStyle::Bars && marked() == "..x");
    click(*styles[0]);
    CHECK(LoadWave(last).style == WaveStyle::Line && done && marked() == "x.." && last[L"later"].AsInt() == 5);

    const auto inks = All<InkSpot>(look);
    CHECK(inks.size() == 2 && inks[0]->Chosen() && inks[0]->Tip() == L"强调色" && inks[1]->Tip() == L"白色");
    click(*inks[1]);
    CHECK(!LoadWave(last).accent && inks[1]->Chosen() && !inks[0]->Chosen() && !pictures[1]->Shown().accent);

    const auto mirrored = All<ui::Toggle>(features), fade = All<ui::Toggle>(hiding);
    CHECK(mirrored.size() == 1 && fade.size() == 1);
    click(*mirrored[0]);
    CHECK(!LoadWave(last).mirrored && LoadWave(last).fade && !pictures[1]->Shown().mirrored);
    click(*fade[0]);
    CHECK(!LoadWave(last).fade);

    const auto sliders = All<ui::Slider>(look);
    CHECK(sliders.size() == 2);
    ui::Call(sliders[1]->onCommit, 0.9f);
    CHECK(ui::Near(LoadWave(last).smoothing, 0.9f) && sliders[1]->Tip() == L"90%");
    ui::Call(sliders[0]->onChange, 0.5f);
    CHECK(!done && LoadWave(last).lineWidth == 4.5f);
    ui::Call(sliders[0]->onCommit, 1.0f);
    CHECK(done);
    // Each change has all the earlier ones in it.
    const WaveSettings now = LoadWave(last);
    CHECK(now.style == WaveStyle::Line && !now.accent && !now.mirrored && !now.fade && now.lineWidth == 8 && ui::Near(now.smoothing, 0.9f));

    // Everything, a and b: the system sounds are no program that could be listened to.
    auto sources = All<ui::DropDown>(look);
    CHECK(sources.size() == 1 && sources[0]->Selected() == 0);
    ui::Call(sources[0]->onSelect, 2);
    CHECK(LoadWave(last).program == L"b" && LoadWave(last).programName == L"b" && room.type->Summary(last) == L"b");
    CHECK(sources[0]->Selected() == 2);
    room.sessions->Quit(2);
    room.sessions->Tell();
    CHECK(sources[0]->Selected() == 2);  // still chosen: it waits
    ui::Call(sources[0]->onSelect, 0);
    CHECK(LoadWave(last).program.empty() && room.type->Summary(last) == L"系统音频");
    layer.Root().RemoveAll();
    CHECK(room.sessions->Subscribers() == 0);
}
