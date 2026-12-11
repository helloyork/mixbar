#include "features/panels/volume_panel.h"

#include <cmath>
#include <map>

#include "core/log.h"
#include "core/tr.h"
#include "features/panels/volume_rows.h"
#include "ui/canvas.h"
#include "ui/controls.h"
#include "ui/layout.h"
#include "ui/picture.h"
#include "ui/scene.h"
#include "ui/scroll.h"

namespace mixbar {

namespace {

using namespace ui;

constexpr wchar_t kEqualizer = 0xE9E9, kBell = 0xEA8F, kSpeakers = 0xE7F5;

constexpr wchar_t kSounds = 0xE995, kMuted = 0xE74F;

// ---- strips

constexpr float kStrip = 76, kStripGap = 2, kEdge = 8;
constexpr int kNameLines = 2;

// Whose strip it is: a picture with the name under it, which has room for two lines whether it needs them or not, so that
// all faders are the same height. A name that does not fit is the tip.
class Head : public Column {
public:
    Head() : Column(6) {
        picture_ = &Add<Picture>();
        glyph_ = &Add<Icon>(wchar_t(0), 24.0f);
        for (View* v : {static_cast<View*>(picture_), static_cast<View*>(glyph_)}) {
            v->SetSize(28, 28);
            v->SetAlign(Align::Center);
            v->SetVisible(false);
        }
        name_ = &Add<Label>(L"", TextStyle::Caption);
        name_->SetWrap(true, kNameLines);
        name_->SetTextAlign(TextAlign::Center);
        name_->SetHeight(kNameLines * LineHeight(TextStyle::Caption));
    }
    void SetProgram(const std::wstring& path) {
        picture_->SetProgram(path);
        Show(picture_);
    }
    void SetGlyph(wchar_t glyph) {
        glyph_->SetGlyph(glyph);
        Show(glyph_);
    }
    void SetName(const std::wstring& name) {
        if (name == name_->Text()) return;
        name_->SetText(name);
        TextBlock all(name, TextStyle::Caption);
        all.SetWrap(true);
        SetTip(all.Measure(kStrip - 2 * kSide).h > kNameLines * LineHeight(TextStyle::Caption) ? name : L"");
    }
    void SetDim(bool dim) {
        picture_->SetOpacity(dim ? 0.4f : 1.0f);
        const Color ink = dim ? theme::kTextFaint : theme::kText;
        glyph_->SetColor(ink);
        name_->SetColor(ink);
    }

    static constexpr float kSide = 4;  // from the strip's edge

protected:
    bool TakesPointer() const override { return true; }  // for the tip

private:
    void Show(View* face) {
        picture_->SetVisible(face == picture_);
        glyph_->SetVisible(face == glyph_);
    }
    Picture* picture_;
    Icon* glyph_;
    Label* name_;
};

// One column of the mixer: whose it is, a fader, what it is set to in percent, and buttons. The device's volume, or a
// program's. The mouse wheel turns the volume by a percent a notch anywhere on it.
class Strip : public ListRow {
public:
    std::function<void(float volume)> onVolume;  // in whole percents, which is what the strip says
    std::function<void(bool muted)> onMute;

protected:
    Strip() : ListRow(0, Direction::Down) {
        SetWidth(kStrip);
        SetAlign(Align::Stretch);
        SetPadding({Head::kSide, 8, Head::kSide, 8});
        head_ = &Add<Head>();
        fader_ = &Add<Fader>();
        fader_->SetGrow(1);
        fader_->SetAlign(Align::Center);
        fader_->SetMargin({0, 8, 0, 8});
        fader_->onChange = [this](float value) {
            ShowPercent();
            Call(onVolume, std::round(value * 100) / 100);
        };
        percent_ = &Add<Label>(L"", TextStyle::Strong);
        percent_->SetTextAlign(TextAlign::Center);
        buttons_ = &Add<Row>(4.0f);
        buttons_->SetAlign(Align::Center);
        buttons_->SetMargin({0, 6, 0, 0});
        mute_ = &AddButton();
        mute_->onClick = [this] { Call(onMute, !muted_); };
    }

    IconButton& AddButton() {
        IconButton& b = buttons_->Add<IconButton>();
        b.SetSize(32, 30);
        b.SetQuiet(true);
        return b;
    }

    // `byUser`: they have muted it, and nobody else.
    void Show(const std::wstring& name, float volume, bool muted, bool byUser) {
        muted_ = muted;
        head_->SetName(name);
        head_->SetDim(muted);
        fader_->SetMuted(muted);
        fader_->SetValue(volume);
        mute_->SetGlyph(muted ? kMuted : kSounds);
        mute_->SetTint(muted && byUser ? std::optional<Color>(theme::kOff) : std::nullopt);
        mute_->SetTip(Tr(muted ? Str::Unmute : Str::Mute));
        percent_->SetColor(muted ? theme::kTextFaint : theme::kText);
        ShowPercent();
    }
    void ShowPercent() { percent_->SetText(Fmt(L"%d%%", static_cast<int>(std::lround(fader_->Value() * 100)))); }

    bool OnWheel(const PointerEvent& e, float notches) override {
        if (e.sideways) return false;
        if (fader_->Enabled()) fader_->Turn(notches);
        return true;
    }

    Head* head_;
    Fader* fader_;
    Label* percent_;
    Row* buttons_;
    IconButton* mute_;

private:
    bool muted_ = false;
};

class DeviceStrip : public Strip {
public:
    DeviceStrip() { fader_->SetMetered(false); }
    void Bind(const std::wstring& device, wchar_t glyph, float volume, bool muted) {
        head_->SetGlyph(glyph);
        Show(Tr(Str::MasterVolume), volume, muted, true);
        head_->SetTip(device);
    }
};

class ProgramStrip : public Strip {
public:
    std::function<void(bool on)> onSolo;

    ProgramStrip() {
        solo_ = &AddButton();
        solo_->SetIconText(kSoloIcon);
        solo_->onClick = [this] { Call(onSolo, !solo_->Filled()); };
    }

    void Bind(const VolumeRow& row) {
        if (row.system) head_->SetGlyph(kBell);
        else head_->SetProgram(row.path);
        Show(row.name, row.volume, row.muted, !row.silenced);
        fader_->SetLevel(row.level);
        fader_->SetEnabled(!row.soundless);
        mute_->SetEnabled(!row.soundless);
        solo_->SetFilled(row.solo);
        solo_->SetTip(Tr(row.solo ? Str::TurnOffSolo : Str::Solo));
        SetCurrent(row.front);
        SetEnabled(!row.gone);
        if (row.soundless) percent_->SetText({});
        else if (row.gone) percent_->SetText(Tr(Str::Closed));
    }

private:
    IconButton* solo_;
};

// Between the device and the programs.
class Upright : public View {
protected:
    Size OnMeasure(Size) override { return {std::max(1.0f, std::floor(Scale())) / Scale(), 0}; }
    void Paint(Canvas& canvas) override { canvas.Fill(LocalBounds(), 0, theme::kDivider); }
};

// The wheel scrolls the programs wherever no strip wants it for its volume.
class Mixer : public Row {
public:
    SideList* list = nullptr;

protected:
    bool TakesPointer() const override { return true; }
    bool OnWheel(const PointerEvent&, float notches) override { return list->Visible() && list->Turn(notches); }
};

// ---- the panel

class VolumePanel : public Panel {
public:
    VolumePanel(Services& services, std::shared_ptr<audio::Sessions> sessions, std::shared_ptr<SoloStatus> solo,
                std::function<audio::VolumeEndpoint()> find)
        : Panel(services, {.id = L"volume",
                           .title = Str::AppVolume,
                           .railName = Str::RailAppVolume,
                           .glyph = kEqualizer,
                           .intent = Intent::Control,
                           .size = {Width(6), 400},
                           .least = {Width(2), 280},
                           .refresh = 0.033f,
                           .openAtFirst = true}),
          sessions_(std::move(sessions)),
          solo_(std::move(solo)),
          master_(std::move(find)) {}

    std::unique_ptr<View> CreateView() override {
        auto content = std::make_unique<Mixer>();
        content->SetPadding({kEdge, 0, 0, 0});
        device_ = &content->Add<DeviceStrip>();
        device_->SetMargin({0, 0, 0, kEdge});
        device_->onVolume = [this](float volume) {
            master_.Set(static_cast<int>(std::lround(volume * 100)));
            ReadDevice();
        };
        device_->onMute = [this](bool muted) {
            master_.SetMuted(muted);
            ReadDevice();
        };
        divider_ = &content->Add<Upright>();
        divider_->SetAlign(Align::Stretch);
        divider_->SetMargin({kEdge, 8, kEdge, 16});
        list_ = content->list = &content->Add<SideList>();
        list_->SetGrow(1);
        list_->SetAlign(Align::Stretch);
        list_->SetMargin({0, 0, kEdge, 0});
        list_->Content().SetPadding({0, 0, 0, kEdge});  // the bar is below the strips
        list_->Content().SetGap(kStripGap);
        nothing_ = &content->Add<Placeholder>();
        nothing_->SetGrow(1);
        nothing_->SetAlign(Align::Stretch);

        rows_.Reopen();
        asked_ = false;
        reading_ = 0;
        alive_ = std::make_shared<int>(0);
        listening_ = sessions_->Subscribe(Alive([this](const audio::Listing& l) { Take(l, false); }));
        master_.Watch([this] { ReadDevice(); });
        soloWatch_ = solo_->Watch([this] { Read(false); });
        ShowDevice();
        ShowPrograms();
        return content;
    }

    void DestroyView() override {
        soloWatch_.reset();
        master_.Release();
        listening_.reset();
        alive_.reset();
        // Put away in the middle of a drag: what was set last still counts.
        if (!waiting_.empty()) Send({});
        sending_ = false;
        device_ = nullptr;
        divider_ = nullptr;
        list_ = nullptr;
        nothing_ = nullptr;
    }

    void Refresh() override {
        if (!list_) return;
        // Which window is in front is asked each time, and whose it is only when it is another. The peaks are
        // only read while somebody plays, and never twice at once: if the sessions' thread is late, so are we.
        const HWND front = services_.shell.Foreground();
        if (!asked_ || front != front_) {
            asked_ = true;
            front_ = front;
            Read(true);
        } else if (reading_ == 0 && rows_.Playing()) {
            Read(false);
        }
        if (rows_.Arrange(Now(), Held())) ShowPrograms();
    }

private:
    // So wide that this many programs are to be seen beside the device, without a piece of the next.
    static constexpr float Width(int programs) {
        return kEdge + kStrip + kEdge + 1 + kEdge + programs * (kStrip + kStripGap) - kStripGap + kEdge;
    }
    static double Now() { return static_cast<double>(GetTickCount64()) / 1000; }

    // An answer that comes when the view has gone is for nobody.
    audio::Sessions::Handler Alive(audio::Sessions::Handler f) {
        return [alive = std::weak_ptr<int>(alive_), f = std::move(f)](const audio::Listing& l) {
            if (!alive.expired()) f(l);
        };
    }

    // ---- the programs

    // Someone is pointing at the strips or dragging one of their faders: they stay where they are.
    bool Held() const { return list_->Hovered() || (list_->GetScene() && list_->GetScene()->Captured()); }

    void Read(bool front) {
        ++reading_;
        sessions_->Read(front ? front_ : nullptr, Alive([this, front, window = front_](const audio::Listing& l) {
            --reading_;
            if (front && window == front_) rows_.SetFront(l.front);
            Take(l, true);
        }));
    }

    void Take(const audio::Listing& l, bool peaks) {
        rows_.Update(l, Now(), peaks, solo_.get());
        known_ = true;
        rows_.Arrange(Now(), Held());
        ShowPrograms();
    }

    void ShowPrograms() {
        const bool noDevice = !shown_.there;
        const bool none = known_ && rows_.Rows().empty();
        list_->SetVisible(!noDevice && !none);
        nothing_->SetVisible(noDevice || none);
        divider_->SetVisible(!noDevice);
        if (noDevice) nothing_->Set(Tr(Str::NoOutputDevices));
        else if (none) nothing_->Set(Tr(Str::NoAppsUsingAudio));
        list_->Sync<ProgramStrip>(rows_.Rows(), [](const VolumeRow& r) { return r.key; },
                                  [this](ProgramStrip& strip, const VolumeRow& r) {
                                      strip.Bind(r);
                                      if (strip.onVolume) return;  // it is for the same program as long as it lives
                                      strip.onVolume = [this, key = r.key](float volume) { Change(rows_.SetVolume(key, volume)); };
                                      strip.onMute = [this, key = r.key](bool muted) { Change(rows_.SetMuted(key, muted)); };
                                      strip.onSolo = [this, key = r.key](bool on) {
                                          const HWND window = services_.shell.Foreground();
                                          if (on) solo_->Start(key, window);
                                          else solo_->End(window);
                                      };
                                  });
    }

    // One change at a time is under way. A hand on a fader makes new ones faster than the audio service takes
    // them; what has not been sent when the next one comes is replaced by it.
    void Change(std::vector<audio::Change> changes) {
        for (audio::Change& c : changes) {
            audio::Change& w = waiting_[c.instance];
            w.instance = c.instance;
            if (c.muted) w.muted = c.muted;
            if (c.volume) w.volume = c.volume;
        }
        ShowPrograms();
        if (sending_ || waiting_.empty()) return;
        sending_ = true;
        Send(Alive([this](const audio::Listing& l) {
            sending_ = false;
            Take(l, false);
            Change({});
        }));
    }

    void Send(audio::Sessions::Handler done) {
        std::vector<audio::Change> changes;
        for (auto& [instance, change] : waiting_) changes.push_back(std::move(change));
        waiting_.clear();
        rows_.Sent(sessions_->Apply(std::move(changes), std::move(done)));
    }

    // ---- the device

    void ReadDevice() {
        if (!master_.Known()) return;
        const bool was = shown_.there;
        shown_.there = master_.Ok();
        if (shown_.there) {
            shown_.name = master_.DeviceName();
            shown_.glyph = audio::Glyph(master_.Form());
            shown_.volume = std::max(0, master_.Percent()) / 100.0f;
            shown_.muted = master_.Muted();
        }
        ShowDevice();
        if (shown_.there != was) ShowPrograms();
    }

    void ShowDevice() {
        device_->SetVisible(shown_.there);
        device_->SetEnabled(!shown_.name.empty());
        device_->Bind(shown_.name, shown_.glyph, shown_.volume, shown_.muted);
    }

    const std::shared_ptr<audio::Sessions> sessions_;
    const std::shared_ptr<SoloStatus> solo_;
    audio::MasterVolume master_;

    // What was last known stays from one view to the next, and is corrected a moment after it is shown: better than
    // a panel that comes up empty each time.
    VolumeRows rows_;
    bool known_ = false;
    struct Device {
        bool there = true;  // until it is known
        std::wstring name;
        wchar_t glyph = kSpeakers;
        float volume = 0;
        bool muted = false;
    } shown_;

    // Only with a view.
    DeviceStrip* device_ = nullptr;
    View* divider_ = nullptr;
    SideList* list_ = nullptr;
    Placeholder* nothing_ = nullptr;
    std::shared_ptr<int> alive_;
    std::unique_ptr<audio::Subscription> listening_;
    std::shared_ptr<void> soloWatch_;
    HWND front_ = nullptr;  // the window last asked about
    bool asked_ = false;
    int reading_ = 0;       // answers on their way
    bool sending_ = false;  // a change is on its way
    std::map<std::wstring, audio::Change> waiting_;  // by session
};

}  // namespace

std::unique_ptr<Panel> MakeVolumePanel(Services& services, std::shared_ptr<audio::Sessions> sessions,
                                       std::shared_ptr<SoloStatus> solo, std::function<audio::VolumeEndpoint()> find) {
    return std::make_unique<VolumePanel>(services, std::move(sessions), std::move(solo), std::move(find));
}

}  // namespace mixbar
