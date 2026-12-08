#include "features/panels/volume_panel.h"

#include <objbase.h>

#include <cmath>

#include "check.h"
#include "fake_volume.h"
#include "features/panels/volume_rows.h"
#include "panel_stage.h"
#include "posted.h"

using namespace mixbar;

namespace {

bool Near(float a, float b, float by = 0.0011f) { return std::fabs(a - b) <= by; }

const std::wstring kGame = L"C:\\Games\\game.exe", kChat = L"C:\\Apps\\chat.exe", kMusic = L"C:\\Apps\\music.exe",
                   kZip = L"C:\\Apps\\zip.exe";
audio::Target Front(const std::wstring& path, DWORD pid) { return {pid, path, path}; }

// The rules alone, with a clock of their own.
struct Table {
    FakeSessions sessions;
    VolumeRows rows;
    double now = 1000;

    // A program that plays at this peak, or only has a session.
    FakeSessions::Session& Add(const std::wstring& path, DWORD pid, float peak = 0) {
        FakeSessions::Session& s = sessions.Play(path, pid);
        s.peak = peak;
        s.active = peak > 0;
        return s;
    }
    FakeSessions::Session& Of(DWORD pid) {
        for (FakeSessions::Session& s : sessions.world)
            if (s.pid == pid) return s;
        static FakeSessions::Session none;
        return none;
    }
    // The peaks are read, and the rows put in order. Their names without ".exe".
    std::wstring Read(bool hold = false) {
        rows.Update(sessions.List(), now, true);
        rows.Arrange(now, hold);
        return Order();
    }
    std::wstring Order() const {
        std::wstring all;
        for (const VolumeRow& r : rows.Rows())
            all += (all.empty() ? L"" : L" ") + r.name.substr(0, r.name.find(L'.')) + (r.front ? L"*" : L"") + (r.gone ? L"-" : L"");
        return all;
    }
    const VolumeRow& Row(const std::wstring& key) const {
        for (const VolumeRow& r : rows.Rows())
            if (r.key == key) return r;
        static const VolumeRow none;
        return none;
    }
    // Carries the changes out as they are.
    void Do(const std::vector<audio::Change>& changes) {
        for (const audio::Change& c : changes)
            for (FakeSessions::Session& s : sessions.world) {
                if (s.instance != c.instance) continue;
                if (c.volume) s.volume = *c.volume;
                if (c.muted) s.muted = *c.muted;
            }
    }
};

}  // namespace

// ---- the order

TEST(VolumeRowsAreTheOneInFrontThenWhoPlaysThenTheRest) {
    Table t;
    t.sessions.PlaySystemSounds().peak = 0.5f;
    t.Add(kZip, 1);
    t.Add(kMusic, 2, 0.4f);
    t.Add(kChat, 3, 0.1f);
    t.Add(kGame, 4);
    t.rows.SetFront(Front(kGame, 4));
    CHECK(t.Read() == L"game* chat music zip #system");
    // Nobody in front, or somebody without sound.
    t.rows.SetFront({});
    CHECK(t.Read() == L"chat music game zip #system");
    t.rows.SetFront(Front(L"C:\\Apps\\editor.exe", 9));
    CHECK(t.Read() == L"chat music game zip #system");
}

TEST(VolumeRowsStayForAWhileWhenTheirProgramFallsSilent) {
    Table t;
    t.Add(kChat, 1);
    t.Add(kMusic, 2, 0.4f);
    t.rows.SetFront({});
    CHECK(t.Read() == L"music chat");
    t.Of(2).peak = 0;  // between two pieces
    t.now += 9;
    CHECK(t.Read() == L"music chat");
    t.now += 2;
    CHECK(t.Read() == L"chat music");
    // It goes by the clock, also when nothing is said about the sessions any more.
    t.Of(2).peak = 0.4f;
    CHECK(t.Read() == L"music chat");
    t.now += 11;
    CHECK(t.rows.Arrange(t.now, false) && t.Order() == L"chat music");
    CHECK(!t.rows.Arrange(t.now, false));
}

TEST(VolumeRowsDoNotMoveBecauseOfAMute) {
    Table t;
    t.Add(kChat, 1);
    t.Add(kMusic, 2, 0.4f);
    t.rows.SetFront({});
    t.Read();
    t.Of(2).muted = true;
    t.now += 60;
    CHECK(t.Read() == L"music chat");
    t.Of(2).muted = false;
    t.Of(2).volume = 0;
    t.now += 60;
    CHECK(t.Read() == L"music chat");
}

TEST(VolumeRowsHoldStillWhileSomebodyPointsAtThem) {
    Table t;
    t.sessions.PlaySystemSounds().active = false;
    t.Add(kChat, 1);
    t.Add(kMusic, 2, 0.4f);
    t.Add(kZip, 3);
    t.rows.SetFront({});
    CHECK(t.Read() == L"music chat zip #system");

    // Others begin and stop, another program comes to the front, one exits and two start.
    t.Of(3).active = true, t.Of(3).peak = 0.9f;
    t.Of(2).peak = 0;
    t.now += 60;
    t.rows.SetFront(Front(kZip, 3));
    CHECK(t.Read(true) == L"music chat zip* #system");
    t.sessions.Quit(1);
    CHECK(t.Read(true) == L"music chat- zip* #system");
    CHECK(t.rows.SetVolume(kChat, 0.5f).empty() && t.rows.SetMuted(kChat, true).empty());
    t.Add(kGame, 4, 0.5f);
    CHECK(t.Read(true) == L"music chat- zip* #system game");
    t.Add(kChat, 5, 0.5f);  // started again: its old place is still there
    CHECK(t.Read(true) == L"music chat zip* #system game");
    t.sessions.Quit(2);
    t.Read(true);
    // Let go.
    CHECK(t.Read() == L"zip* chat game #system");
}

TEST(VolumeRowsAreInOrderFromTheStartWhereverThePointerIs) {
    // The panel opens under a pointer that is on it already. The first list has neither peaks nor the front.
    Table t;
    t.Add(kChat, 1);
    t.Add(kMusic, 2, 0.4f);
    t.Add(kZip, 3);
    t.rows.Update(t.sessions.List(), t.now, false);
    t.rows.Arrange(t.now, true);
    CHECK(t.Order() == L"chat music zip");
    t.rows.SetFront(Front(kZip, 3));
    CHECK(t.Read(true) == L"zip* music chat");
    t.rows.SetFront(Front(kChat, 1));
    CHECK(t.Read(true) == L"zip music chat*");  // from then on they hold still

    // The next time it opens, the last order is where it begins.
    t.rows.Reopen();
    CHECK(t.Order() == L"zip music chat*" && !t.rows.Playing());
    t.rows.SetFront(Front(kChat, 1));
    CHECK(t.Read(true) == L"chat* music zip");
}

// ---- one slider for several sessions

TEST(VolumeOfSeveralSessionsKeepsTheirRelation) {
    Table t;
    t.Add(kChat, 1).volume = 0.8f;
    t.Add(kChat, 2).volume = 0.4f;
    t.Read();
    CHECK(t.rows.Rows().size() == 1 && Near(t.Row(kChat).volume, 0.8f));

    const auto set = [&](float volume) {
        t.Do(t.rows.SetVolume(kChat, volume));
        t.rows.Sent(0);
        t.Read();
    };
    set(0.5f);
    CHECK(Near(t.Of(1).volume, 0.5f) && Near(t.Of(2).volume, 0.25f) && Near(t.Row(kChat).volume, 0.5f));
    set(1);
    CHECK(Near(t.Of(1).volume, 1) && Near(t.Of(2).volume, 0.5f));
    // Through next to nothing, where there is no telling them apart, and nothing.
    set(0.01f);
    set(0);
    CHECK(t.Of(1).volume == 0 && t.Of(2).volume == 0 && t.Row(kChat).volume == 0);
    set(0.6f);
    CHECK(Near(t.Of(1).volume, 0.6f) && Near(t.Of(2).volume, 0.3f));
}

TEST(VolumeOfSeveralSessionsFollowsWhatOthersSet) {
    Table t;
    t.Add(kChat, 1).volume = 0.8f;
    t.Add(kChat, 2).volume = 0.4f;
    t.Read();
    // Somebody sets one of them in the volume mixer: that is the relation from now on.
    t.Of(2).volume = 0.8f;
    t.Read();
    t.Do(t.rows.SetVolume(kChat, 0.4f));
    CHECK(Near(t.Of(1).volume, 0.4f) && Near(t.Of(2).volume, 0.4f));
    t.rows.Sent(0);
    // One was turned off there by itself, and stays off.
    t.Of(2).volume = 0;
    t.Read();
    t.Do(t.rows.SetVolume(kChat, 1));
    CHECK(Near(t.Of(1).volume, 1) && t.Of(2).volume == 0);
    t.rows.Sent(0);
    // Until it is the only one there is: then the slider means it.
    t.Read();
    t.sessions.Quit(1);
    t.Read();
    CHECK(t.Row(kChat).volume == 0);
    t.Do(t.rows.SetVolume(kChat, 0.7f));
    CHECK(Near(t.Of(2).volume, 0.7f));
}

TEST(VolumeOfSeveralSessionsIsThatOfTheLoudestThatIsLeft) {
    Table t;
    t.Add(kChat, 1).volume = 0.8f;
    t.Add(kChat, 2).volume = 0.4f;
    t.Read();
    t.sessions.Quit(1);
    t.Read();
    CHECK(Near(t.Row(kChat).volume, 0.4f));
    t.Do(t.rows.SetVolume(kChat, 0.5f));
    CHECK(Near(t.Of(2).volume, 0.5f));
    t.rows.Sent(0);
    // A new one, as loud as Windows remembers it.
    t.Add(kChat, 3).volume = 1;
    t.Read();
    CHECK(Near(t.Row(kChat).volume, 1));
    t.Do(t.rows.SetVolume(kChat, 0.5f));
    CHECK(Near(t.Of(2).volume, 0.25f) && Near(t.Of(3).volume, 0.5f));
}

TEST(VolumeMuteIsForEverySessionAndOneThatIsHeardIsNotMuted) {
    Table t;
    t.Add(kChat, 1).muted = true;
    t.Add(kChat, 2);
    t.Read();
    CHECK(!t.Row(kChat).muted);
    t.Do(t.rows.SetMuted(kChat, true));
    CHECK(t.Of(1).muted && t.Of(2).muted && t.Row(kChat).muted);
    t.Do(t.rows.SetMuted(kChat, false));
    CHECK(!t.Of(1).muted && !t.Of(2).muted);
}

TEST(VolumeListsFromBeforeAChangeAreNotBelieved) {
    Table t;
    t.Add(kChat, 1).volume = 0.8f;
    t.Add(kMusic, 2).volume = 0.8f;
    t.Read();
    const audio::Listing old = t.sessions.List();
    t.rows.SetVolume(kChat, 0.3f);
    t.rows.SetMuted(kChat, true);
    t.rows.Update(old, t.now, false);  // before it was even sent
    CHECK(Near(t.Row(kChat).volume, 0.3f) && t.Row(kChat).muted);
    t.rows.Sent(7);
    audio::Listing before = old;
    before.applied = 6;
    before.sessions[1].volume = 0.5f;  // the other program is as that list says
    t.rows.Update(before, t.now, true);
    CHECK(Near(t.Row(kChat).volume, 0.3f) && t.Row(kChat).muted && Near(t.Row(kMusic).volume, 0.5f));
    // With it, whatever the list says holds, also that somebody else was faster.
    audio::Listing after = old;
    after.applied = 7;
    t.rows.Update(after, t.now, false);
    CHECK(Near(t.Row(kChat).volume, 0.8f) && !t.Row(kChat).muted);
}

TEST(VolumeLevelsAreWhatIsHeard) {
    Table t;
    t.Add(kChat, 1, 0.5f).volume = 0.8f;
    t.Read();
    CHECK(Near(t.Row(kChat).level, 0.5f));  // half of what the slider allows
    // A loud session that is turned down does not count for more than is heard of it.
    t.Add(kChat, 2, 1.0f).volume = 0.2f;
    t.Read();
    CHECK(Near(t.Row(kChat).level, 0.5f));
    t.Of(1).muted = true;
    t.Read();
    CHECK(Near(t.Row(kChat).level, 0.25f));  // 1.0 * 0.2, of 0.8
    t.Of(2).muted = true;
    t.Read();
    CHECK(t.Row(kChat).level == 0);
    t.Of(2).muted = false;
    t.Of(2).active = t.Of(1).active = false;  // stopped: the meter may still show its last peak
    t.Read();
    CHECK(t.Row(kChat).level == 0 && !t.rows.Playing());
}

// ---- the panel

namespace {

struct Bench {
    Bench() {
        sessions->PlaySystemSounds().active = false;
        sessions->remembered.clear();
    }
    ~Bench() { stage = nullptr; }

    // Where the panel gets the device from, with a copy of it: that happens on another thread, which may only come to it
    // when the test is over.
    std::function<audio::VolumeEndpoint()> Find() const {
        return [device = device] { return device; };
    }

    void Open(ui::Size size = {}) {
        stage = nullptr;
        if (!panel) panel = MakeVolumePanel(around.services, sessions, solo, Find());
        stage = std::make_unique<PanelStage>(*panel, size.w > 0 ? size : panel->Info().size, 1.0f);
        Settle();
        // The device is found on another thread.
        HandleUntil([&] { return Says(*stage->content, device.volume ? device.name : L"没有可用的输出设备"); });
        stage->scene.Layout();
    }
    // Everything that was asked for is answered.
    void Settle() {
        for (int i = 0; i < 3; ++i) {
            sessions->Pump();
            stage->Step();
        }
    }
    FakeSessions::Session& Play(const std::wstring& path, DWORD pid, float set = 1, float peak = 0) {
        FakeSessions::Session& s = sessions->Play(path, pid);
        s.volume = set;
        s.peak = peak;
        s.active = peak > 0;
        return s;
    }
    FakeSessions::Session& Of(DWORD pid) {
        for (FakeSessions::Session& s : sessions->world)
            if (s.pid == pid) return s;
        static FakeSessions::Session none;
        return none;
    }
    ui::List& List() { return *FindView<ui::List>(*stage->content); }
    ui::View& Row(const std::wstring& key) { return *List().RowFor(key); }
    ui::Slider& Slider(ui::View& row) { return *FindView<ui::Slider>(row); }
    std::wstring Percent(ui::View& row) { return Texts(row)[1]; }
    ui::Point Cap(ui::Slider& s, float value) {
        const ui::Rect r = s.WindowBounds();
        return {r.x + s.Track().CapCenter(value), r.Center().y};
    }
    std::wstring Order() {
        std::wstring all;
        for (const auto& row : List().Content().Children()) {
            const std::wstring name = Texts(*row)[0];
            all += (all.empty() ? L"" : L" ") + name.substr(0, name.find(L'.'));
        }
        return all;
    }

    const UiThread ui;
    Surroundings around;
    std::shared_ptr<FakeSessions> sessions = std::make_shared<FakeSessions>();
    std::shared_ptr<SoloStatus> solo = std::make_shared<SoloStatus>();
    Microsoft::WRL::ComPtr<FakeVolume> volume = Microsoft::WRL::Make<FakeVolume>();
    audio::VolumeEndpoint device{volume, L"扬声器 (Realtek(R) Audio)", audio::DeviceForm::Speakers};
    std::unique_ptr<Panel> panel;
    std::unique_ptr<PanelStage> stage;
};

}  // namespace

TEST(VolumePanelRowsHoldStillUnderThePointer) {
    Bench b;
    const HWND chat = reinterpret_cast<HWND>(0x10), game = reinterpret_cast<HWND>(0x20);
    b.Play(kChat, 1, 1, 0.5f);
    b.Play(kGame, 2, 1, 0.5f);
    b.Play(kZip, 3);
    b.sessions->fronts = {{chat, Front(kChat, 1)}, {game, Front(kGame, 2)}};
    b.around.shell.front = game;
    b.Open();
    CHECK(b.Order() == L"game chat zip #system");
    CHECK(static_cast<ui::ListRow&>(b.Row(kGame)).Current() && !static_cast<ui::ListRow&>(b.Row(kChat)).Current());

    const ui::Rect second = b.Row(kChat).WindowBounds();
    b.stage->scene.PointerMove(second.Center());
    b.around.shell.front = chat;
    b.Settle();
    CHECK(static_cast<ui::ListRow&>(b.Row(kChat)).Current() && b.Order() == L"game chat zip #system");
    b.sessions->Quit(2);
    b.sessions->Tell();
    b.Settle();
    CHECK(b.Order() == L"game chat zip #system" && b.Row(kChat).WindowBounds().y == second.y);
    CHECK(Texts(b.Row(kGame))[1] == L"已退出" && !b.Row(kGame).Enabled());
    b.stage->scene.PointerLeave();
    b.Settle();
    CHECK(b.Order() == L"chat zip #system");
}

TEST(VolumePanelSetsWhatIsDraggedAndDoesNotFallBehind) {
    Bench b;
    b.Play(kChat, 1, 0.8f);
    b.Play(kChat, 2, 0.4f);
    b.Open();
    ui::Slider& slider = b.Slider(b.Row(kChat));
    CHECK(Near(slider.Value(), 0.8f) && b.Percent(b.Row(kChat)) == L"80%");

    b.stage->scene.PointerDown(b.Cap(slider, 0.8f));
    for (float v = 0.79f; v > 0.505f; v -= 0.01f) b.stage->scene.PointerMove(b.Cap(slider, v));
    b.stage->scene.PointerMove(b.Cap(slider, 0.5f));
    CHECK(b.Percent(b.Row(kChat)) == L"50%" && Near(b.Of(1).volume, 0.8f));
    b.sessions->Tell();  // a list from before all this does not move the slider
    CHECK(Near(slider.Value(), 0.5f, 0.005f));
    b.sessions->Pump();
    // Thirty movements in the time one change takes are two changes: the first, and the last.
    CHECK(b.sessions->applies == 2);
    CHECK(Near(b.Of(1).volume, 0.5f) && Near(b.Of(2).volume, 0.25f));
    b.stage->scene.PointerUp(b.Cap(slider, 0.5f));
    b.Settle();
    CHECK(b.sessions->applies == 2 && Near(slider.Value(), 0.5f) && b.Percent(b.Row(kChat)) == L"50%");
}

TEST(VolumePanelPutAwayInTheMiddleOfADragSetsTheLastPlace) {
    Bench b;
    b.Play(kChat, 1, 0.8f);
    b.Open();
    ui::Slider& slider = b.Slider(b.Row(kChat));
    b.stage->scene.PointerDown(b.Cap(slider, 0.8f));
    b.stage->scene.PointerMove(b.Cap(slider, 0.6f));
    b.stage->scene.PointerMove(b.Cap(slider, 0.2f));
    b.stage = nullptr;
    b.sessions->Pump();
    CHECK(Near(b.Of(1).volume, 0.2f));
    b.Open();
    CHECK(Near(b.Slider(b.Row(kChat)).Value(), 0.2f));
}

TEST(VolumePanelWheelTurnsAPercentANotchAnywhereOnARow) {
    Bench b;
    b.Play(kChat, 1, 0.5f);
    for (DWORD pid = 10; pid < 30; ++pid) b.Play(L"C:\\Many\\program" + std::to_wstring(pid) + L".exe", pid);
    b.Open();
    const ui::Rect row = b.Row(kChat).WindowBounds();
    for (const float x : {row.x + 20, row.x + 60, row.Right() - 20}) b.stage->scene.PointerWheel({x, row.y + 12}, 1);
    b.Settle();
    CHECK(Near(b.Of(1).volume, 0.53f) && b.Percent(b.Row(kChat)) == L"53%");
    b.stage->scene.PointerWheel(b.Cap(b.Slider(b.Row(kChat)), 0.1f), -5);
    b.Settle();
    CHECK(Near(b.Of(1).volume, 0.48f) && b.List().Offset() == 0);
    for (int i = 0; i < 4; ++i) b.stage->scene.PointerWheel(row.Center(), 0.25f);  // a touchpad
    b.Settle();
    CHECK(Near(b.Of(1).volume, 0.49f));
}

TEST(VolumePanelShowsWhatOthersDoAndMutes) {
    Bench b;
    b.Play(kChat, 1, 0.5f, 0.3f);
    b.Open();
    b.Of(1).volume = 0.9f;
    b.sessions->Tell();
    CHECK(Near(b.Slider(b.Row(kChat)).Value(), 0.9f) && b.Percent(b.Row(kChat)) == L"90%");
    b.sessions->MuteByHand(1, true);
    b.sessions->Tell();
    CHECK(b.Slider(b.Row(kChat)).Muted());

    b.Settle();
    b.stage->Click(*FindView<ui::IconButton>(b.Row(kChat)));
    CHECK(!b.Slider(b.Row(kChat)).Muted() && b.sessions->Muted(1));  // shown at once, and done a moment later
    b.Settle();
    CHECK(!b.sessions->Muted(1));
    b.stage->Click(*FindView<ui::IconButton>(b.Row(kChat)));
    b.Settle();
    CHECK(b.sessions->Muted(1) && b.Slider(b.Row(kChat)).Muted());

    b.Play(kMusic, 2);
    b.sessions->Tell();
    b.stage->Step();
    CHECK(b.List().RowFor(kMusic) != nullptr);
}

TEST(VolumePanelSaysWhoseSoloItIsAndEndsIt) {
    Bench b;
    b.Play(kChat, 1);
    b.Play(kMusic, 2);
    b.around.shell.front = reinterpret_cast<HWND>(0x30);
    std::vector<HWND> ended;
    b.solo->SetEnd([&](HWND window) {
        ended.push_back(window);
        b.solo->Set(false, {});
    });
    b.Open();
    CHECK(!Says(*b.stage->content, L"Solo"));
    b.solo->Set(true, {1, kChat, L"聊天"});
    b.stage->scene.Layout();
    CHECK(Says(*b.stage->content, L"Solo：聊天"));
    const ui::Button& end = *FindView<ui::Button>(*b.stage->content);
    const ui::Point at = end.WindowBounds().Center();
    b.stage->Click(at);
    CHECK(ended == std::vector<HWND>{reinterpret_cast<HWND>(0x30)});
    // The strip stays under the pointer, so a second click does nothing to the row that was behind it.
    b.Settle();
    CHECK(Says(*b.stage->content, L"Solo 已结束"));
    const int applies = b.sessions->applies;
    b.stage->Click(at);
    b.Settle();
    CHECK(ended.size() == 1 && b.sessions->applies == applies);
    b.stage->scene.PointerLeave();
    b.Settle();
    CHECK(!Says(*b.stage->content, L"Solo"));

    // It was on before the panel came into view.
    b.solo->Set(true, {1, kChat, L"聊天"});
    b.Open();
    CHECK(Says(*b.stage->content, L"Solo：聊天"));
}

TEST(VolumePanelHasTheDeviceOnTop) {
    Bench b;
    b.Play(kChat, 1);
    b.Open();
    ui::View& row = *FindView<ui::ListRow>(*b.stage->content);
    CHECK(Texts(row)[0] == b.device.name && b.Percent(row) == L"50%");
    b.volume->Change(0.3f, GUID{1});  // the volume keys
    CHECK(HandleUntil([&] { return b.Percent(row) == L"30%"; }));
    b.stage->scene.PointerWheel(row.WindowBounds().Center(), 2);
    CHECK(Near(b.volume->level, 0.32f) && b.Percent(row) == L"32%");
    ui::Slider& slider = b.Slider(row);
    b.stage->scene.PointerDown(b.Cap(slider, 0.32f));
    b.stage->scene.PointerMove(b.Cap(slider, 0.7f));
    b.stage->scene.PointerUp(b.Cap(slider, 0.7f));
    CHECK(Near(b.volume->level, 0.7f) && b.Percent(row) == L"70%");
    b.stage->Click(*FindView<ui::IconButton>(row));
    CHECK(b.volume->muted && slider.Muted());
    b.stage->scene.PointerWheel(row.WindowBounds().Center(), 1);  // turned up, it is heard again
    CHECK(!b.volume->muted && !slider.Muted() && Near(b.volume->level, 0.71f));
    CHECK(b.sessions->applies == 0);
}

TEST(VolumePanelWithNothingToShowSaysSo) {
    Bench b;
    b.sessions->world.clear();
    b.Open();
    CHECK(Says(*b.stage->content, L"没有正在使用声音的程序") && Says(*b.stage->content, b.device.name));
    b.Play(kChat, 1);
    b.sessions->Tell();
    b.stage->Step();
    CHECK(!Says(*b.stage->content, L"没有") && b.List().Count() == 1);

    b.stage = nullptr;
    b.panel = nullptr;
    b.device = {};
    b.Open();
    CHECK(Says(*b.stage->content, L"没有可用的输出设备") && !FindView<ui::List>(*b.stage->content));
    CHECK(!FindView<ui::Slider>(*b.stage->content));
}

TEST(VolumePanelAsksForPeaksOnlyWhileSomebodyPlaysAndItIsSeen) {
    Bench b;
    b.Play(kChat, 1);
    b.panel = MakeVolumePanel(b.around.services, b.sessions, b.solo, b.Find());
    b.panel->Start();
    CHECK(b.sessions->Subscribers() == 0 && b.sessions->reads == 0 && b.volume->Listeners() == 0);
    b.panel->Stop();

    b.Open();
    CHECK(b.sessions->Subscribers() == 1 && b.volume->Listeners() == 1);
    const auto reads = [&b](double seconds) {
        const int before = b.sessions->reads;
        for (const double end = b.stage->time + seconds; b.stage->time < end;) {
            b.sessions->Pump();
            b.stage->Step();
        }
        return b.sessions->reads - before;
    };
    CHECK(reads(1) == 0);
    b.Of(1).active = true;
    b.Of(1).peak = 0.2f;
    b.sessions->Tell();
    const int playing = reads(1);
    CHECK(playing >= 20 && playing <= 31);
    // The sessions' thread is busy with something else: the questions do not pile up.
    const int before = b.sessions->reads;
    b.stage->Run(1);
    CHECK(b.sessions->reads - before <= 1);
    b.sessions->Pump();
    b.Of(1).active = false;
    b.sessions->Tell();
    CHECK(reads(1) <= 1);

    // Out of sight, with an answer still on its way.
    b.Of(1).active = true;
    b.sessions->Tell();
    b.stage->Step();
    b.stage->Hide();
    b.sessions->Pump();
    CHECK(b.sessions->Subscribers() == 0 && reads(1) == 0);
    CHECK(HandleUntil([&] {
        ui_thread::Post([] {});  // keeps the loop turning: the device is let go of on another thread
        return b.volume->Listeners() == 0;
    }));
}
