#include "features/panels/volume_panel.h"

#include <cmath>
#include <map>

#include "core/log.h"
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

constexpr wchar_t kEqualizer = 0xE9E9, kHeadphone = 0xE7F6, kBell = 0xEA8F, kSpeakers = 0xE7F5;

wchar_t VolumeGlyph(float volume, bool muted) {
    return muted ? 0xE74F : volume > 0.5f ? 0xE995 : volume > 0 ? 0xE993 : 0xE992;
}

// ---- rows

// A picture, a name, a slider with its percentage, and mute: the device's volume, or a program's. The mouse
// wheel turns the volume by a percent a notch anywhere on it.
class VolumeLine : public ListRow {
public:
    std::function<void(float volume)> onVolume;  // in whole percents, which is what the row says
    std::function<void(bool muted)> onMute;

protected:
    explicit VolumeLine(std::unique_ptr<Slider> slider) : ListRow(12), slider_(slider.get()) {
        SetPadding({10, 6, 6, 4});
        icon_ = &Add<Picture>();
        icon_->SetSize(28, 28);
        auto& middle = Add<Column>();
        middle.SetGrow(1);
        auto& line = middle.Add<Row>(8.0f);
        name_ = &line.Add<Label>(L"", TextStyle::Body);
        name_->SetGrow(1);
        percent_ = &line.Add<Label>(L"", TextStyle::Caption);
        percent_->SetWidth(36);  // 「100%」 and 「已退出」: the name must not move with the number
        percent_->SetTextAlign(TextAlign::Far);
        slider_->SetHeight(24);
        slider_->onChange = [this](float value) {
            ShowPercent();
            Call(onVolume, std::round(value * 100) / 100);
        };
        middle.Insert(1, std::move(slider));
        mute_ = &Add<IconButton>();
        mute_->onClick = [this] { Call(onMute, !muted_); };
    }

    void Show(const std::wstring& name, float volume, bool muted) {
        muted_ = muted;
        name_->SetText(name);
        name_->SetColor(muted ? theme::kTextDim : theme::kText);
        icon_->SetOpacity(muted ? 0.45f : 1.0f);
        slider_->SetValue(volume);
        // As it is in the hand, when it is held.
        mute_->SetGlyph(VolumeGlyph(slider_->Value(), muted));
        mute_->SetTint(muted ? std::optional<Color>(theme::kOff) : std::nullopt);
        ShowPercent();
    }
    void ShowPercent() { percent_->SetText(Fmt(L"%d%%", static_cast<int>(std::lround(slider_->Value() * 100)))); }

    bool OnWheel(const PointerEvent&, float notches) override {
        slider_->Turn(notches);
        return true;
    }

    Slider* const slider_;
    Picture* icon_;
    Label* name_;
    Label* percent_;
    IconButton* mute_;

private:
    bool muted_ = false;
};

class DeviceRow : public VolumeLine {
public:
    DeviceRow() : VolumeLine(std::make_unique<Slider>()) {}

    void Bind(const std::wstring& name, wchar_t glyph, float volume, bool muted) {
        icon_->SetGlyph(glyph);
        slider_->SetMuted(muted);
        Show(name, volume, muted);
    }
};

class ProgramRow : public VolumeLine {
public:
    ProgramRow() : VolumeLine(std::make_unique<LevelSlider>()), level_(static_cast<LevelSlider*>(slider_)) {}

    void Bind(const VolumeRow& row) {
        if (row.system) icon_->SetGlyph(kBell);
        else icon_->SetProgram(row.path);
        level_->SetMuted(row.muted);
        Show(row.name, row.volume, row.muted);
        level_->SetLevel(row.level);
        SetCurrent(row.front);
        SetEnabled(!row.gone);
        if (row.gone) percent_->SetText(L"已退出");
    }

private:
    LevelSlider* const level_;
};

// ---- Solo

// Below the programs, so that none of them moves when it comes. It goes when the pointer has left it: the second
// click of a double click on 「结束」 must not land on the program that would be there.
class SoloStrip : public Row {
public:
    SoloStrip() : Row(12) {
        SetPadding({14, 7, 7, 7});
        icon_ = &Add<Icon>(kHeadphone, 16.0f);
        auto& words = Add<Column>();
        words.SetGrow(1);
        title_ = &words.Add<Label>(L"", TextStyle::Body);
        detail_ = &words.Add<Label>(L"", TextStyle::Caption);
        end_ = &Add<Button>(L"结束");
        end_->onClick = [this] { Call(onEnd); };
    }
    std::function<void()> onEnd;

    void Set(bool on, const std::wstring& program) {
        title_->SetText(on ? L"Solo：" + program : L"Solo 已结束");
        detail_->SetText(on ? L"其他程序已静音" : L"其他程序的声音已恢复");
        icon_->SetColor(on ? theme::Accent().bright : theme::kTextDim);
        end_->SetEnabled(on);
        if (on == on_) return;
        on_ = on;
        Invalidate();
    }

protected:
    bool TakesPointer() const override { return true; }
    void Paint(Canvas& canvas) override {
        const Color accent = theme::Accent().bright;
        canvas.Fill(LocalBounds(), theme::kRadiusControl, on_ ? accent.Alpha(0.13f) : White(0.05f));
        canvas.Border(LocalBounds(), theme::kRadiusControl, on_ ? accent.Alpha(0.28f) : White(0.08f));
    }

private:
    bool on_ = false;
    Icon* icon_;
    Label* title_;
    Label* detail_;
    Button* end_;
};

// ---- the panel

class VolumePanel : public Panel {
public:
    VolumePanel(Services& services, std::shared_ptr<audio::Sessions> sessions, std::shared_ptr<SoloStatus> solo,
                std::function<audio::VolumeEndpoint()> find)
        : Panel(services, {.id = L"volume",
                           .title = L"应用音量",
                           .glyph = kEqualizer,
                           .intent = Intent::Control,
                           .size = {380, 460},
                           .least = {260, 241},  // the device, and two programs or one and Solo, without a piece of the next
                           .refresh = 0.033f,
                           .openAtFirst = true}),
          sessions_(std::move(sessions)),
          solo_(std::move(solo)),
          master_(std::move(find)) {}

    std::unique_ptr<View> CreateView() override {
        auto content = std::make_unique<Column>();
        device_ = &content->Add<DeviceRow>();
        device_->SetMargin({8, 8, 8, 8});
        device_->onVolume = [this](float volume) {
            master_.Set(static_cast<int>(std::lround(volume * 100)));
            ReadDevice();
        };
        device_->onMute = [this](bool muted) {
            master_.SetMuted(muted);
            ReadDevice();
        };
        divider_ = &content->Add<Divider>();
        list_ = &content->Add<List>();
        list_->SetGrow(1);
        list_->Content().SetPadding(8);
        list_->Content().SetGap(2);
        nothing_ = &content->Add<Placeholder>();
        nothing_->SetGrow(1);
        foot_ = &content->Add<Column>();
        foot_->Add<Divider>();
        strip_ = &foot_->Add<SoloStrip>();
        strip_->SetMargin(8);
        strip_->onEnd = [this] { solo_->End(services_.shell.Foreground()); };
        foot_->SetVisible(false);

        rows_.Reopen();
        asked_ = false;
        reading_ = 0;
        alive_ = std::make_shared<int>(0);
        listening_ = sessions_->Subscribe(Alive([this](const audio::Listing& l) { Take(l, false); }));
        master_.Watch([this] { ReadDevice(); });
        soloWatch_ = solo_->Watch([this] { ShowSolo(); });
        ShowDevice();
        ShowPrograms();
        ShowSolo();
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
        foot_ = nullptr;
        strip_ = nullptr;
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
        ShowSolo();
    }

private:
    static double Now() { return static_cast<double>(GetTickCount64()) / 1000; }

    // An answer that comes when the view has gone is for nobody.
    audio::Sessions::Handler Alive(audio::Sessions::Handler f) {
        return [alive = std::weak_ptr<int>(alive_), f = std::move(f)](const audio::Listing& l) {
            if (!alive.expired()) f(l);
        };
    }

    // ---- the programs

    // Someone is pointing at the rows or dragging one of their sliders: they stay where they are.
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
        rows_.Update(l, Now(), peaks);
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
        if (noDevice) nothing_->Set(kSpeakers, L"没有可用的输出设备", L"连接扬声器或耳机后会显示音量。");
        else if (none) nothing_->Set(kEqualizer, L"没有正在使用声音的程序", L"程序开始播放后会出现在这里。");
        list_->Sync<ProgramRow>(rows_.Rows(), [](const VolumeRow& r) { return r.key; },
                                [this](ProgramRow& row, const VolumeRow& r) {
                                    row.Bind(r);
                                    if (row.onVolume) return;  // a row is for the same program as long as it lives
                                    row.onVolume = [this, key = r.key](float volume) { Change(rows_.SetVolume(key, volume)); };
                                    row.onMute = [this, key = r.key](bool muted) { Change(rows_.SetMuted(key, muted)); };
                                });
    }

    // One change at a time is under way. A hand on a slider makes new ones faster than the audio service takes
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

    // ---- Solo

    void ShowSolo() {
        if (!strip_) return;
        if (solo_->On()) {
            strip_->Set(true, solo_->Target().name);
            foot_->SetVisible(true);
        } else if (foot_->Visible()) {
            if (strip_->Hovered()) strip_->Set(false, {});
            else foot_->SetVisible(false);
        }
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
    DeviceRow* device_ = nullptr;
    View* divider_ = nullptr;
    List* list_ = nullptr;
    Placeholder* nothing_ = nullptr;
    Column* foot_ = nullptr;  // what is round the strip
    SoloStrip* strip_ = nullptr;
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
