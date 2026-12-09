// Views that the panels which listen or record are put together from.
#pragma once

#include <functional>
#include <string>

#include "features/panels/listening.h"
#include "ui/canvas.h"
#include "ui/controls.h"
#include "ui/picture.h"
#include "ui/scene.h"
#include "ui/scroll.h"

namespace mixbar {

// Calls `tick` again and again for as long as it is in a scene, each time after as many seconds as `tick`
// said. That makes it the clock of a panel: there is none while the panel cannot be seen. Takes no room.
class Ticker : public ui::View {
public:
    explicit Ticker(std::function<double()> tick) : tick_(std::move(tick)) {}
    void Soon();  // now, instead of when it was due

protected:
    ui::Size OnMeasure(ui::Size) override { return {}; }
    void OnAttached() override;
    void OnReset() override;

private:
    void Arm(double seconds);

    const std::function<double()> tick_;
    ui::Scene::Timer timer_ = 0;
};

// A list that knows whether somebody is about to click in it.
class CalmList : public ui::List {
public:
    // The pointer is on it and has moved or pressed within the last seconds. One that was left lying there does
    // not count: the rows would never find their order.
    bool InUse() const;

protected:
    void OnMove(const ui::PointerEvent& e) override;
    bool OnWheel(const ui::PointerEvent& e, float notches) override;

private:
    double used_ = -1e9;
};

// ---- A program in a row

// Its icon; for the system sounds, which are no program, a bell.
class SourceIcon : public ui::View {
public:
    SourceIcon();
    void Set(const audio::Source& who, bool faint = false);

protected:
    ui::Size OnMeasure(ui::Size) override { return {24, 24}; }

private:
    ui::Picture* program_;
    ui::Icon* bell_;
};

// Its name. Where that is cut short, all of it is in the tip.
class NameLabel : public ui::Label {
public:
    void Set(const std::wstring& name);

protected:
    bool TakesPointer() const override { return true; }
};

// Mutes it, and takes that back.
class MuteButton : public ui::IconButton {
public:
    MuteButton();
    void Set(ProgramMutes::State state);
};

// A row that is a bar itself, as long as something is loud, with what is in the row lying on it. The bar of a steady
// sound has the accent colour, dark enough that the same white text can be read on it and beside it.
class BarRow : public ui::ListRow {
public:
    // The longest bar ends so far from the right end of the row: a button there is not to lie on it.
    BarRow(float gap, float beside) : ListRow(gap), beside_(beside) {}
    void SetBar(float share, bool steady);  // 0 to 1. It gets there calmly
    float Share() const { return share_; }
    bool Steady() const { return steady_; }

protected:
    void Paint(ui::Canvas& canvas) override;
    void OnHoverChanged() override {}  // there is nothing to press but the button
    void OnFrame(double now) override;
    void OnReset() override;

private:
    float Longest() const;
    float End() const;  // of the bar as it is now

    const float beside_;
    float share_ = 0;
    bool steady_ = false;
    ui::Transition length_;
    float drawn_ = 0;
};
// The colour of such a bar, from the fill of the accent.
ui::Color SteadyBar(ui::Color accentFill);

// ---- A stretch of time

// Fills a stretch nothing is known about, because nobody was recording yet. It must not look like silence.
void PaintUnknown(ui::Canvas& canvas, const ui::Rect& r);

// A few words in the middle of a picture of sound, whatever is drawn behind them.
class StateWords : public ui::View {
public:
    StateWords();
    void Set(std::wstring text);  // empty for none

protected:
    ui::Size OnMeasure(ui::Size available) override { return available; }
    void OnLayout() override;
    void Paint(ui::Canvas& canvas) override;

private:
    ui::Label* text_;
};

// The sign for "this is being recorded".
class RecordingDot : public ui::View {
protected:
    ui::Size OnMeasure(ui::Size) override { return {15, 15}; }
    void Paint(ui::Canvas& canvas) override;
};

// The button a panel is for, where its words say what it would do now and so change.
class SayingButton : public ui::Button {
public:
    using Button::Button;
    void Say(const std::wstring& words);
    const std::wstring& Says() const { return says_; }

private:
    std::wstring says_;
};

}  // namespace mixbar
