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
    // The same with Solo: " solo", " silenced" or " muted" behind the name.
    std::wstring ReadWith(const SoloStatus& solo, bool hold = false) {
        rows.Update(sessions.List(), now, true, &solo);
        rows.Arrange(now, hold);
        std::wstring all;
        for (const VolumeRow& r : rows.Rows())
            all += (all.empty() ? L"" : L", ") + r.name.substr(0, r.name.find(L'.')) + (r.gone ? L"-" : L"") +
                   (r.solo ? L" solo" : L"") + (r.soundless ? L" soundless" : L"") +
                   (r.silenced ? L" silenced" : r.muted ? L" muted" : L"");
        return all;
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

// ---- Solo

namespace {

// Says about the sessions what it is told to say.
struct SaidSolo : SoloStatus::Control {
    void Start(const std::wstring&, HWND) override {}
    void End(HWND) override {}
    bool Heard(const audio::Session& s) const override { return s.program == heard; }
    bool Silenced(const audio::Session& s) const override { return s.muted && s.pid != byHand; }

    std::wstring heard;
    DWORD byHand = 0;
    SoloStatus status;
    SaidSolo() { status.SetControl(this); }
    void On(const std::wstring& path, DWORD pid) {
        heard = path;
        status.Set(true, {pid, path, path.substr(path.find_last_of(L'\\') + 1)});
    }
};

}  // namespace

TEST(VolumeRowsTellSolosMutesFromTheUsers) {
    Table t;
    SaidSolo solo;
    t.Add(kChat, 1);
    t.Add(kGame, 2, 0.5f);
    t.Add(kMusic, 3);
    t.rows.SetFront({});
    CHECK(t.ReadWith(solo.status) == L"game, chat, music");
    solo.On(kGame, 2);
    solo.byHand = 3;
    t.Of(1).muted = t.Of(3).muted = true;
    CHECK(t.ReadWith(solo.status) == L"game solo, chat silenced, music muted");
    // Of two sessions, the user had muted one: without Solo the program would be heard.
    t.Add(kMusic, 4).muted = true;
    CHECK(t.ReadWith(solo.status) == L"game solo, chat silenced, music silenced");
    // Unmuted and muted again here, it is the user's doing from the first moment.
    t.rows.SetMuted(kChat, false);
    CHECK(!t.Row(kChat).muted && !t.Row(kChat).silenced);
    t.rows.SetMuted(kChat, true);
    CHECK(t.Row(kChat).muted && !t.Row(kChat).silenced);
    t.rows.Sent(0);
    solo.status.Set(false, {});
    CHECK(t.ReadWith(solo.status) == L"game, chat silenced, music silenced");  // about to be given back
    t.Of(1).muted = t.Of(4).muted = false;
    CHECK(t.ReadWith(solo.status) == L"game, chat, music");
}

TEST(VolumeRowsHaveTheProgramOfASoloAlsoWhenItHasNoSound) {
    Table t;
    SaidSolo solo;
    t.Add(kChat, 1).muted = true;
    t.rows.SetFront({});
    const std::wstring editor = L"c:\\apps\\editor.exe";
    solo.On(editor, 9);
    CHECK(t.ReadWith(solo.status) == L"editor solo soundless, chat silenced");
    CHECK(t.rows.SetVolume(editor, 0.5f).empty() && t.rows.SetMuted(editor, true).empty() && !t.rows.Playing());
    CHECK(t.ReadWith(solo.status) == L"editor solo soundless, chat silenced");
    t.rows.SetFront(Front(editor, 9));
    t.ReadWith(solo.status);
    CHECK(t.Row(editor).front);
    // It begins to play: the same row. It stops and closes its session, and is still there.
    t.Add(editor, 9, 0.4f);
    CHECK(t.ReadWith(solo.status, true) == L"editor solo, chat silenced" && t.Row(editor).front);
    t.sessions.Quit(9);
    CHECK(t.ReadWith(solo.status, true) == L"editor solo soundless, chat silenced");
    // Over: with the pointer there, it only keeps its place.
    solo.status.Set(false, {});
    t.Of(1).muted = false;
    CHECK(t.ReadWith(solo.status, true) == L"editor- soundless, chat");
    CHECK(t.ReadWith(solo.status) == L"chat");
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
        if (!panel) panel = MakeVolumePanel(around.services, sessions, solo.status, Find());
        stage = std::make_unique<PanelStage>(*panel, size.w > 0 ? size : panel->Info().size, 1.0f);
        Settle();
        // The device is found on another thread.
        HandleUntil([&] { return device.volume ? Device().Enabled() : Says(*stage->content, L"无输出设备"); });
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
    ui::SideList& List() { return *FindView<ui::SideList>(*stage->content); }
    ui::View& Strip(const std::wstring& key) { return *List().RowFor(key); }
    ui::View& Device() { return *stage->content->Children().front(); }
    ui::Fader& Fader(ui::View& strip) { return *FindView<ui::Fader>(strip); }
    ui::IconButton& Mute(ui::View& strip) { return *FindViews<ui::IconButton>(strip)[0]; }
    ui::IconButton& Solo(ui::View& strip) { return *FindViews<ui::IconButton>(strip)[1]; }
    std::wstring Percent(ui::View& strip) { return Texts(strip)[1]; }
    ui::Point Cap(ui::Fader& f, float value) { return f.WindowBounds().Origin() + f.CapAt(value); }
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
    SoloOver solo{around, sessions};
    Microsoft::WRL::ComPtr<FakeVolume> volume = Microsoft::WRL::Make<FakeVolume>();
    audio::VolumeEndpoint device{volume, L"扬声器 (Realtek(R) Audio)", audio::DeviceForm::Speakers};
    std::unique_ptr<Panel> panel;
    std::unique_ptr<PanelStage> stage;
};

}  // namespace

TEST(VolumePanelStripsHoldStillUnderThePointer) {
    Bench b;
    const HWND chat = reinterpret_cast<HWND>(0x10), game = reinterpret_cast<HWND>(0x20);
    b.Play(kChat, 1, 1, 0.5f);
    b.Play(kGame, 2, 1, 0.5f);
    b.Play(kZip, 3);
    b.sessions->fronts = {{chat, Front(kChat, 1)}, {game, Front(kGame, 2)}};
    b.around.shell.front = game;
    b.Open();
    CHECK(b.Order() == L"game chat zip #system");
    CHECK(static_cast<ui::ListRow&>(b.Strip(kGame)).Current() && !static_cast<ui::ListRow&>(b.Strip(kChat)).Current());

    const ui::Rect second = b.Strip(kChat).WindowBounds();
    b.stage->scene.PointerMove(second.Center());
    b.around.shell.front = chat;
    b.Settle();
    CHECK(static_cast<ui::ListRow&>(b.Strip(kChat)).Current() && b.Order() == L"game chat zip #system");
    b.sessions->Quit(2);
    b.sessions->Tell();
    b.Settle();
    CHECK(b.Order() == L"game chat zip #system" && b.Strip(kChat).WindowBounds() == second);
    CHECK(b.Percent(b.Strip(kGame)) == L"已退出" && !b.Strip(kGame).Enabled());
    b.stage->scene.PointerLeave();
    b.Settle();
    CHECK(b.Order() == L"chat zip #system");
}

TEST(VolumePanelStripsAreAlikeWhateverTheNames) {
    Bench b;
    b.Play(kChat, 1);
    b.Play(kMusic, 2).name = L"名字很长的一个播放器：终极豪华年度完整版 (Ultimate Edition)";
    b.Open();
    const ui::Rect device = b.Device().WindowBounds(), chat = b.Strip(kChat).WindowBounds(), music = b.Strip(kMusic).WindowBounds();
    CHECK(device.y == chat.y && device.h == chat.h && chat.y == music.y && chat.h == music.h && chat.w == music.w);
    const ui::Rect level = b.Fader(b.Strip(kChat)).WindowBounds();
    for (ui::View* strip : {&b.Device(), &b.Strip(kMusic)}) {
        const ui::Rect r = b.Fader(*strip).WindowBounds();
        CHECK(r.y == level.y && r.h == level.h);
    }
    // What was cut is the tip of what stands over the fader, and only then.
    const auto tip = [&](const std::wstring& key) { return b.Strip(key).Children().front()->Tip(); };
    CHECK(tip(kMusic) == b.Of(2).name && tip(kChat).empty());
    CHECK(b.Device().Children().front()->Tip() == b.device.name && Texts(b.Device())[0] == L"主音量");
    // Higher, and all of it goes to the faders.
    b.Open({b.panel->Info().size.w, b.panel->Info().size.h + 200});
    CHECK(b.Fader(b.Strip(kChat)).WindowBounds().h == level.h + 200);
}

TEST(VolumePanelShowsWholeStripsAtTheSizesItComesIn) {
    Bench b;
    for (DWORD pid = 10; pid < 30; ++pid) b.Play(L"C:\\Many\\program" + std::to_wstring(pid) + L".exe", pid);
    for (const bool least : {false, true}) {
        b.Open(least ? b.panel->Info().least : ui::Size{});
        const ui::Rect list = b.List().WindowBounds();
        int whole = 0, cut = 0;
        for (const auto& strip : b.List().Content().Children()) {
            const ui::Rect r = strip->WindowBounds();
            if (r.Right() <= list.Right()) ++whole;
            else if (r.x < list.Right()) ++cut;
        }
        CHECK(whole == (least ? 2 : 6) && cut == 0);
        CHECK(b.Fader(b.Device()).WindowBounds().h >= 60);
    }
}

TEST(VolumePanelSetsWhatIsDraggedAndDoesNotFallBehind) {
    Bench b;
    b.Play(kChat, 1, 0.8f);
    b.Play(kChat, 2, 0.4f);
    b.Open();
    ui::Fader& fader = b.Fader(b.Strip(kChat));
    CHECK(Near(fader.Value(), 0.8f) && b.Percent(b.Strip(kChat)) == L"80%");

    b.stage->scene.PointerDown(b.Cap(fader, 0.8f));
    for (float v = 0.79f; v > 0.505f; v -= 0.01f) b.stage->scene.PointerMove(b.Cap(fader, v));
    b.stage->scene.PointerMove(b.Cap(fader, 0.5f));
    CHECK(b.Percent(b.Strip(kChat)) == L"50%" && Near(b.Of(1).volume, 0.8f));
    b.sessions->Tell();  // a list from before all this does not move the fader
    CHECK(Near(fader.Value(), 0.5f, 0.005f));
    b.sessions->Pump();
    // Thirty movements in the time one change takes are two changes: the first, and the last.
    CHECK(b.sessions->applies == 2);
    CHECK(Near(b.Of(1).volume, 0.5f) && Near(b.Of(2).volume, 0.25f));
    b.stage->scene.PointerUp(b.Cap(fader, 0.5f));
    b.Settle();
    CHECK(b.sessions->applies == 2 && Near(fader.Value(), 0.5f) && b.Percent(b.Strip(kChat)) == L"50%");
}

TEST(VolumePanelPutAwayInTheMiddleOfADragSetsTheLastPlace) {
    Bench b;
    b.Play(kChat, 1, 0.8f);
    b.Open();
    ui::Fader& fader = b.Fader(b.Strip(kChat));
    b.stage->scene.PointerDown(b.Cap(fader, 0.8f));
    b.stage->scene.PointerMove(b.Cap(fader, 0.6f));
    b.stage->scene.PointerMove(b.Cap(fader, 0.2f));
    b.stage = nullptr;
    b.sessions->Pump();
    CHECK(Near(b.Of(1).volume, 0.2f));
    b.Open();
    CHECK(Near(b.Fader(b.Strip(kChat)).Value(), 0.2f));
}

TEST(VolumePanelWheelTurnsAPercentANotchAnywhereOnAStrip) {
    Bench b;
    b.Play(kChat, 1, 0.5f);
    for (DWORD pid = 10; pid < 30; ++pid) b.Play(L"C:\\Many\\program" + std::to_wstring(pid) + L".exe", pid);
    b.Open();
    const ui::Rect strip = b.Strip(kChat).WindowBounds();
    for (const float y : {strip.y + 4, strip.y + 50, strip.Center().y, strip.Bottom() - 24, strip.Bottom() - 6})
        b.stage->scene.PointerWheel({strip.x + 6, y}, 1);
    b.Settle();
    CHECK(Near(b.Of(1).volume, 0.55f) && b.Percent(b.Strip(kChat)) == L"55%");
    b.stage->scene.PointerWheel(b.Cap(b.Fader(b.Strip(kChat)), 0.1f), -5);
    b.Settle();
    CHECK(Near(b.Of(1).volume, 0.50f) && b.List().Offset() == 0);
    for (int i = 0; i < 4; ++i) b.stage->scene.PointerWheel(strip.Center(), 0.25f);  // a touchpad
    b.Settle();
    CHECK(Near(b.Of(1).volume, 0.51f));
}

TEST(VolumePanelScrollsSidewaysAndTheDeviceStays) {
    Bench b;
    for (DWORD pid = 10; pid < 30; ++pid) b.Play(L"C:\\Many\\program" + std::to_wstring(pid) + L".exe", pid, 0.5f);
    b.Open();
    const ui::Rect device = b.Device().WindowBounds(), list = b.List().WindowBounds();
    const auto settled = [&] {
        b.stage->Run(0.5);
        return b.List().Offset();
    };
    // With Shift: over a strip, over the device, and over the line between them.
    b.stage->scene.PointerWheel({list.Center().x, list.Center().y}, -1, true);
    const float notch = settled();
    CHECK(Near(notch, 78));  // one strip
    b.stage->scene.PointerWheel(device.Center(), -1, true);
    CHECK(Near(settled(), 2 * notch));
    const ui::Point between{(device.Right() + list.x) / 2, list.Center().y};
    b.stage->scene.PointerWheel(between, -1, true);
    CHECK(Near(settled(), 3 * notch));
    // Without: where there is no strip.
    b.stage->scene.PointerWheel(between, -1);
    CHECK(Near(settled(), 4 * notch));
    b.stage->scene.PointerWheel({list.Center().x, list.Bottom() - 5}, -1);
    CHECK(Near(settled(), 5 * notch));
    // By its bar, which is below all buttons.
    const float lowest = b.Mute(*b.List().Content().Children()[6]).WindowBounds().Bottom();
    CHECK(lowest <= list.Bottom() - 12);
    b.stage->scene.PointerDown({list.Right() - 10, list.Bottom() - 4});
    b.stage->scene.PointerUp({list.Right() - 10, list.Bottom() - 4});
    CHECK(Near(settled(), b.List().MaxOffset(), 12));
    CHECK(b.Device().WindowBounds() == device);
    for (const FakeSessions::Session& s : b.sessions->world) CHECK(s.system || Near(s.volume, 0.5f));
    CHECK(Near(b.volume->level, 0.5f) && b.sessions->applies == 0);
}

TEST(VolumePanelShowsWhatOthersDoAndMutes) {
    Bench b;
    b.Play(kChat, 1, 0.5f, 0.3f);
    b.Open();
    b.Of(1).volume = 0.9f;
    b.sessions->Tell();
    CHECK(Near(b.Fader(b.Strip(kChat)).Value(), 0.9f) && b.Percent(b.Strip(kChat)) == L"90%");
    b.sessions->MuteByHand(1, true);
    b.sessions->Tell();
    CHECK(b.Fader(b.Strip(kChat)).Muted() && b.Mute(b.Strip(kChat)).Tip() == L"取消静音");

    b.Settle();
    b.stage->Click(b.Mute(b.Strip(kChat)));
    CHECK(!b.Fader(b.Strip(kChat)).Muted() && b.sessions->Muted(1));  // shown at once, and done a moment later
    b.Settle();
    CHECK(!b.sessions->Muted(1));
    b.stage->Click(b.Mute(b.Strip(kChat)));
    b.Settle();
    CHECK(b.sessions->Muted(1) && b.Fader(b.Strip(kChat)).Muted());

    b.Play(kMusic, 2);
    b.sessions->Tell();
    b.stage->Step();
    CHECK(b.List().RowFor(kMusic) != nullptr);
}

TEST(VolumePanelStartsMovesAndEndsSolo) {
    Bench b;
    b.Play(kChat, 1);
    b.Play(kMusic, 2);
    b.Play(kGame, 3);
    b.sessions->MuteByHand(3, true);
    b.around.shell.front = reinterpret_cast<HWND>(0x30);
    b.Open();
    // Who is on, and who is silent. The user's own mute is another colour than Solo's, so it is told apart here too.
    const auto look = [&] {
        std::wstring all;
        for (const std::wstring& key : {kChat, kMusic, kGame, std::wstring(L"system")}) {
            ui::View& strip = b.Strip(key);
            CHECK(b.Solo(strip).IconText() == kSoloIcon);  // on, off, and on a strip that Solo has silenced
            all += b.Solo(strip).Filled() ? L'S' : b.Fader(strip).Muted() ? L'm' : L'-';
        }
        return all;
    };
    CHECK(look() == L"--m-" && b.Solo(b.Strip(kChat)).Tip() == L"Solo");
    b.stage->Click(b.Solo(b.Strip(kChat)));
    b.Settle();
    CHECK(look() == L"Smmm" && b.Solo(b.Strip(kChat)).Tip() == L"关闭 Solo");
    CHECK(!b.sessions->Muted(1) && b.sessions->Muted(2) && b.sessions->Muted(3) && b.sessions->Muted(0));
    CHECK(b.around.notices.shown.size() == 1 && b.around.notices.shown[0].window == b.around.shell.front);

    // Over to another.
    b.stage->Click(b.Solo(b.Strip(kMusic)));
    b.Settle();
    CHECK(look() == L"mSmm" && b.sessions->Muted(1) && !b.sessions->Muted(2));
    // The same button ends it, and the user's mute is as it was.
    b.stage->Click(b.Solo(b.Strip(kMusic)));
    b.Settle();
    CHECK(look() == L"--m-" && !b.solo.status->On());
    CHECK(!b.sessions->Muted(1) && !b.sessions->Muted(2) && b.sessions->Muted(3) && !b.sessions->Muted(0));
}

TEST(VolumePanelShowsASoloFromTheWheelAndTakesItOver) {
    Bench b;
    b.Play(kChat, 1);
    b.Play(kMusic, 2);
    b.sessions->front = Front(kChat, 1);
    b.solo.Sector().Run(nullptr);
    b.sessions->Pump();
    b.Open();  // it was on before the panel came into view
    CHECK(b.Solo(b.Strip(kChat)).Filled() && !b.Solo(b.Strip(kMusic)).Filled() && b.Fader(b.Strip(kMusic)).Muted());
    b.stage->Click(b.Solo(b.Strip(kMusic)));
    b.Settle();
    CHECK(!b.Solo(b.Strip(kChat)).Filled() && b.Solo(b.Strip(kMusic)).Filled() && b.sessions->Muted(1) && !b.sessions->Muted(2));
    b.solo.Sector().Run(nullptr);  // and the wheel ends it
    b.Settle();
    CHECK(!b.Solo(b.Strip(kMusic)).Filled() && !b.Fader(b.Strip(kChat)).Muted() && !b.sessions->Muted(1));

    // For a program without sound: it gets a strip on which nothing but Solo can be used.
    const std::wstring editor = L"c:\\apps\\editor.exe";
    b.sessions->front = Front(editor, 9);
    b.solo.Sector().Run(nullptr);
    b.Settle();
    ui::View& strip = b.Strip(editor);
    CHECK(b.Solo(strip).Filled() && !b.Fader(strip).Enabled() && !b.Mute(strip).Enabled() && b.Solo(strip).Enabled());
    CHECK(Texts(strip).size() == 1);  // no percentage
    b.stage->Click(b.Solo(strip));
    b.stage->scene.PointerLeave();
    b.Settle();
    CHECK(!b.solo.status->On() && !b.List().RowFor(editor) && !b.sessions->Muted(1) && !b.sessions->Muted(2));
}

TEST(VolumePanelUnmutesBesideASolo) {
    Bench b;
    b.Play(kChat, 1);
    b.Play(kMusic, 2);
    b.Open();
    b.stage->Click(b.Solo(b.Strip(kChat)));
    b.Settle();
    b.stage->Click(b.Mute(b.Strip(kMusic)));
    b.Settle();
    CHECK(!b.sessions->Muted(1) && !b.sessions->Muted(2) && b.sessions->Muted(0) && b.solo.status->On());
    b.stage->Click(b.Mute(b.Strip(kMusic)));  // muted by hand now: it stays so
    b.Settle();
    b.stage->Click(b.Solo(b.Strip(kChat)));
    b.Settle();
    CHECK(!b.sessions->Muted(1) && b.sessions->Muted(2) && !b.sessions->Muted(0));
}

TEST(VolumePanelHasTheDeviceFirst) {
    Bench b;
    b.Play(kChat, 1);
    b.Open();
    ui::View& strip = b.Device();
    CHECK(Texts(strip)[0] == L"主音量" && b.Percent(strip) == L"50%");
    CHECK(strip.WindowBounds().Right() < b.Strip(kChat).WindowBounds().x && FindViews<ui::IconButton>(strip).size() == 1);
    b.volume->Change(0.3f, GUID{1});  // the volume keys
    CHECK(HandleUntil([&] { return b.Percent(strip) == L"30%"; }));
    b.stage->scene.PointerWheel(strip.WindowBounds().Center(), 2);
    CHECK(Near(b.volume->level, 0.32f) && b.Percent(strip) == L"32%");
    ui::Fader& fader = b.Fader(strip);
    b.stage->scene.PointerDown(b.Cap(fader, 0.32f));
    b.stage->scene.PointerMove(b.Cap(fader, 0.7f));
    b.stage->scene.PointerUp(b.Cap(fader, 0.7f));
    CHECK(Near(b.volume->level, 0.7f) && b.Percent(strip) == L"70%");
    b.stage->Click(b.Mute(strip));
    CHECK(b.volume->muted && fader.Muted());
    b.stage->scene.PointerWheel(strip.WindowBounds().Center(), 1);  // turned up, it is heard again
    CHECK(!b.volume->muted && !fader.Muted() && Near(b.volume->level, 0.71f));
    CHECK(b.sessions->applies == 0);
}

TEST(VolumePanelWithNothingToShowSaysSo) {
    Bench b;
    b.sessions->world.clear();
    b.Open();
    CHECK(Says(*b.stage->content, L"无应用使用音频") && Says(*b.stage->content, L"主音量"));
    b.Play(kChat, 1);
    b.sessions->Tell();
    b.stage->Step();
    CHECK(!Says(*b.stage->content, L"无应用") && b.List().Count() == 1);

    b.stage = nullptr;
    b.panel = nullptr;
    b.device = {};
    b.Open();
    CHECK((Texts(*b.stage->content) == std::vector<std::wstring>{L"无输出设备"}));
    CHECK(!FindView<ui::SideList>(*b.stage->content) && !FindView<ui::Slider>(*b.stage->content));
}

TEST(VolumePanelAsksForPeaksOnlyWhileSomebodyPlaysAndItIsSeen) {
    Bench b;
    b.Play(kChat, 1);
    b.panel = MakeVolumePanel(b.around.services, b.sessions, b.solo.status, b.Find());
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
